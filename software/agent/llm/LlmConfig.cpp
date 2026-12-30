#include "LlmConfig.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <locale>
#include <sstream>
#include <stdexcept>

#include "bb/Agent.h"
#include "bb/ConfigFile.h"

namespace bb {
	namespace {
		// Always with a point, whatever the system's language.
		std::vector<double> Numbers(const std::string &value, std::size_t count) {
			std::istringstream words(value);
			words.imbue(std::locale::classic());
			std::vector<double> numbers;
			for (double number = 0; words >> number;)
				numbers.push_back(number);
			if (!words.eof() || numbers.size() != count ||
			    std::any_of(numbers.begin(), numbers.end(), [](double n) { return !(n >= 0 && n <= 1000); }))
				throw std::runtime_error(count == 1 ? "expected an amount in dollars, such as 0.25"
				                                    : "price is two amounts in dollars, such as 0.10 0.50");
			return numbers;
		}

		void SetLimit(llm::Limits &limits, const std::string &key, const std::string &value) {
			if (key == "day")
				limits.day = Numbers(value, 1)[0];
			else if (key == "month")
				limits.month = Numbers(value, 1)[0];
			else if (key == "minute") {
				if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != std::string::npos)
					throw std::runtime_error("minute is a whole number of requests from 0 to 999");
				limits.minute = std::stoi(value);
			} else
				throw std::runtime_error("unknown setting '" + key + "'");
		}

		void SetComplexity(Complexity &complexity, const std::string &key, const std::string &value) {
			if (key == "words" || key == "always") {
				(key == "words" ? complexity.words : complexity.always) = ReadList(value);
				return;
			}
			int *const number = key == "points"        ? &complexity.points
			                    : key == "longer"      ? &complexity.longer
			                    : key == "much_longer" ? &complexity.much_longer
			                    : key == "sentences"   ? &complexity.sentences
			                                           : nullptr;
			if (!number)
				throw std::runtime_error("unknown setting '" + key + "'");
			if (value.empty() || value.size() > 5 || value.find_first_not_of("0123456789") != std::string::npos)
				throw std::runtime_error(key + " is a whole number");
			*number = std::stoi(value);
		}

		// The commands of one level. A setting in the second file replaces the one before.
		void SetLevel(Agent &agent, LlmConfig &config, LlmConfig::Level level, const std::string &value) {
			for (auto it = config.commands.begin(); it != config.commands.end();)
				it = it->second == level ? config.commands.erase(it) : std::next(it);
			for (const std::string &name : ReadList(value)) {
				const auto command = agent.Commands().All().find(name);
				if (command == agent.Commands().All().end())
					throw std::runtime_error("there is no command '" + name + "'");
				// `do` inside `do` could go on for ever, and `yes` would be the model's own permission.
				if (name == "do" || name == "ask" || name == "yes" || name == "listen" || name.compare(0, 4, "llm ") == 0)
					throw std::runtime_error("a model can never use '" + name + "'");
				config.commands[name] = level;
			}
		}

		void ReadInto(Agent &agent, LlmConfig &config, const std::string &file) {
			ReadConfigFile(agent, file, [&](const std::string &header) -> SetValue {
				std::istringstream words(header);
				std::string kind, name, rest;
				words >> kind >> name >> rest;
				if (kind == "backend" && !name.empty() && rest.empty())
					return [&backend = config.backends[name]](const std::string &key, const std::string &value) {
						SetBackend(backend, key, value);
					};
				if (kind == "route" && (name == "command" || name == "question" || name == "complex") && rest.empty())
					return [&route = config.routes[name]](const std::string &key, const std::string &value) {
						if (key != "use")
							throw std::runtime_error("unknown setting '" + key + "'");
						route = ReadList(value);
					};
				if (kind == "complex" && name.empty())
					return [&complexity = config.complexity](const std::string &key, const std::string &value) {
						SetComplexity(complexity, key, value);
					};
				if (kind == "limits" && name.empty())
					return [&config](const std::string &key, const std::string &value) { SetLimit(config.limits, key, value); };
				if (kind == "commands" && name.empty())
					return [&agent, &config](const std::string &key, const std::string &value) {
						if (key != "run" && key != "ask")
							throw std::runtime_error("unknown setting '" + key + "'");
						SetLevel(agent, config, key == "run" ? LlmConfig::Level::RUN : LlmConfig::Level::ASK, value);
					};
				throw std::runtime_error("a section is [backend NAME], [route command], [route question], [route complex], "
				                         "[complex], [limits] or [commands]");
			});
		}
	} // namespace

	std::vector<std::string> ReadList(const std::string &value) {
		std::vector<std::string> items;
		std::istringstream text(value);
		for (std::string item; std::getline(text, item, ',');) {
			const std::size_t start = item.find_first_not_of(" \t");
			if (start != std::string::npos)
				items.push_back(item.substr(start, item.find_last_not_of(" \t") - start + 1));
		}
		return items;
	}

	void SetBackend(LlmBackend &backend, const std::string &key, const std::string &value) {
		if (key == "url") {
			if (value.compare(0, 7, "http://") != 0 && value.compare(0, 8, "https://") != 0)
				throw std::runtime_error("a url starts with http:// or https://");
			if (value.find('@') != std::string::npos)
				throw std::runtime_error("no user, password or @ in a url");
			backend.url = value;
		} else if (key == "type") {
			if (value != "openai" && value != "claude")
				throw std::runtime_error("type is openai or claude");
			backend.claude = value == "claude";
		} else if (key == "key_file") {
			// Not relative to the config folder: that is in a public repository.
			backend.key_file = HomePath(value);
			if (backend.key_file.empty() || backend.key_file[0] != '/')
				throw std::runtime_error("key_file starts with / or ~/");
		} else if (key == "price") {
			const std::vector<double> prices = Numbers(value, 2);
			backend.price = llm::Price{prices[0], prices[1]};
		} else if (key == "model")
			backend.model = value;
		else if (key == "effort")
			backend.effort = value;
		else if (key == "timeout") {
			if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != std::string::npos ||
			    std::stoi(value) == 0)
				throw std::runtime_error("timeout is a whole number of seconds from 1 to 999");
			backend.timeout = std::stoi(value);
		} else if (key == "private") {
			if (value != "yes" && value != "no")
				throw std::runtime_error("private is yes or no");
			backend.is_private = value == "yes";
		} else
			throw std::runtime_error("unknown setting '" + key + "'");
	}

	void CheckBackend(const LlmBackend &backend, const std::string &where) {
		if (backend.url.empty() || backend.model.empty())
			throw std::runtime_error(where + " needs a url and a model");
		// Without one, the limits could not hold.
		if (!backend.is_private && !backend.price)
			throw std::runtime_error(where + " needs a price, also when it is free");
		if (!backend.key_file.empty() && backend.url.compare(0, 7, "http://") == 0 && !StaysLocal(backend.url))
			throw std::runtime_error(where + " would send its key unencrypted; use https://");
	}

	int Complexity::Score(const std::string &text) const {
		const int size = static_cast<int>(text.size());
		int score = size > much_longer ? 2 : size > longer ? 1 : 0;

		int ends = 0;
		for (std::size_t i = 0; i < text.size(); ++i)
			if (std::strchr(".?!", text[i]) && (i + 1 == text.size() || text[i + 1] == ' '))
				++ends;
		if (text.find_last_of(".?!") != text.size() - 1)
			++ends; // the last one has no mark
		score += ends >= sentences;

		// Whole words only: "plan" is not in "plant". Anything but letters and digits becomes a space.
		std::string plain = " ";
		for (const char c : text)
			plain += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c)))
			                                                     : ' ';
		plain += ' ';
		const auto any = [&plain](const std::vector<std::string> &list) {
			return std::any_of(list.begin(), list.end(),
			                   [&plain](const std::string &word) { return plain.find(" " + word + " ") != std::string::npos; });
		};
		if (any(always))
			return std::max(points, score);
		score += any(words);

		// Code, or a list such as "1) ... 2) ..." or "- ... - ...".
		const auto has = [&text](const char *part) { return text.find(part) != std::string::npos; };
		score += has("```") || has("{") || has("();") || has("==") || (has("1)") && has("2)")) || (has("1.") && has("2.")) ||
		         text.find(" - ") != text.rfind(" - ");
		return score;
	}

	LlmConfig ReadLlmConfig(Agent &agent) {
		LlmConfig config;
		ReadInto(agent, config, "llm.conf");
		const std::string local = "llm.local.conf";
		if (std::filesystem::exists(agent.Path(local)))
			ReadInto(agent, config, local);
		for (const auto &[name, backend] : config.backends) {
			CheckBackend(backend, "[backend " + name + "] in llm.conf");
		}
		if (config.routes["command"].empty())
			throw std::runtime_error("[route command] in llm.conf names no backend");
		if (config.routes["question"].empty())
			config.routes["question"] = config.routes["command"];
		if (config.routes["complex"].empty())
			config.routes["complex"] = config.routes["question"];
		for (const std::string kind : {"command", "question", "complex"}) {
			const std::vector<std::string> &route = config.routes[kind];
			for (const std::string &name : route)
				if (!config.backends.count(name))
					throw std::runtime_error("[route " + kind + "] names '" + name + "', but there is no [backend " + name + "]");
		}
		if (config.commands.empty())
			throw std::runtime_error("[commands] in llm.conf allows no command");
		return config;
	}
} // namespace bb
