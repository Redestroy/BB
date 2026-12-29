#include "LlmConfig.h"

#include <filesystem>
#include <sstream>
#include <stdexcept>

#include "bb/Agent.h"
#include "bb/ConfigFile.h"

namespace bb {
	namespace {
		// "a, b c" as {"a", "b c"}.
		std::vector<std::string> List(const std::string &value) {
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

		// The commands of one level. A setting in the second file replaces the one before.
		void SetLevel(Agent &agent, LlmConfig &config, LlmConfig::Level level, const std::string &value) {
			for (auto it = config.commands.begin(); it != config.commands.end();)
				it = it->second == level ? config.commands.erase(it) : std::next(it);
			for (const std::string &name : List(value)) {
				const auto command = agent.Commands().All().find(name);
				if (command == agent.Commands().All().end())
					throw std::runtime_error("there is no command '" + name + "'");
				// `do` inside `do` could go on for ever, and `yes` would be the model's own permission.
				if (command->second.free_text || name == "yes")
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
				if (kind == "route" && name == "command" && rest.empty())
					return [&config](const std::string &key, const std::string &value) {
						if (key != "use")
							throw std::runtime_error("unknown setting '" + key + "'");
						config.command_route = List(value);
					};
				if (kind == "commands" && name.empty())
					return [&agent, &config](const std::string &key, const std::string &value) {
						if (key != "run" && key != "ask")
							throw std::runtime_error("unknown setting '" + key + "'");
						SetLevel(agent, config, key == "run" ? LlmConfig::Level::RUN : LlmConfig::Level::ASK, value);
					};
				throw std::runtime_error("a section is [backend NAME], [route command] or [commands]");
			});
		}
	} // namespace

	LlmConfig ReadLlmConfig(Agent &agent) {
		LlmConfig config;
		ReadInto(agent, config, "llm.conf");
		const std::string local = "llm.local.conf";
		if (std::filesystem::exists(agent.Path(local)))
			ReadInto(agent, config, local);
		for (const auto &[name, backend] : config.backends)
			if (backend.url.empty() || backend.model.empty())
				throw std::runtime_error("[backend " + name + "] in llm.conf needs a url and a model");
		for (const std::string &name : config.command_route)
			if (!config.backends.count(name))
				throw std::runtime_error("[route command] names '" + name + "', but there is no [backend " + name + "]");
		if (config.command_route.empty())
			throw std::runtime_error("[route command] in llm.conf names no backend");
		if (config.commands.empty())
			throw std::runtime_error("[commands] in llm.conf allows no command");
		return config;
	}
} // namespace bb
