#include "CommandConfig.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <pwd.h>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unistd.h>

#include "bb/Agent.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		using Set = std::function<void(const std::string &key, const std::string &value)>;

		std::string Trim(const std::string &text) {
			const char *const space = " \t\r";
			const std::size_t start = text.find_first_not_of(space);
			return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(space) - start + 1);
		}

		bool StartsWith(const std::string &text, const std::string &start) {
			return text.compare(0, start.size(), start) == 0;
		}

		[[noreturn]] void UnknownKey(const std::string &key) {
			throw std::runtime_error("unknown setting '" + key + "'");
		}

		double Seconds(const std::string &value) {
			char *end = nullptr;
			const double seconds = std::strtod(value.c_str(), &end);
			if (value.empty() || *end || !std::isfinite(seconds) || seconds < 0)
				throw std::runtime_error("expected a number of seconds, not '" + value + "'");
			return seconds;
		}

		std::vector<std::string> CommandWords(const std::string &value) {
			std::vector<std::string> words = SplitWords(value);
			if (words.empty() || words[0].empty())
				throw std::runtime_error("no program given");
			return words;
		}

		// "~/x" is in the home folder of the agent's user.
		std::string HomePath(const std::string &path) {
			if (!StartsWith(path, "~/"))
				return path;
			const char *home = std::getenv("HOME");
			if (!home || !*home) {
				const passwd *user = getpwuid(getuid());
				home = user ? user->pw_dir : "";
			}
			return home + path.substr(1);
		}

		bool IsLocal(const std::string &url) {
			for (const std::string host : {"http://localhost", "http://127.0.0.1"})
				if (StartsWith(url, host) &&
				    (url.size() == host.size() || std::string(":/?").find(url[host.size()]) != std::string::npos))
					return true;
			return false;
		}

		void SetProgram(const Agent &agent, ProgramConfig &program, const std::string &key, const std::string &value) {
			if (key == "run") {
				program.run = CommandWords(value);
				// A name alone is looked up in $PATH; a path starts at the config folder, like every other.
				if (program.run[0].find('/') != std::string::npos)
					program.run[0] = agent.Path(HomePath(program.run[0]));
			} else if (key == "folder")
				program.folder = agent.Path(HomePath(value));
			else if (key == "arguments") {
				if (value != "yes" && value != "no")
					throw std::runtime_error("arguments is yes or no");
				program.arguments = value == "yes";
			} else if (key == "timeout")
				program.timeout = Seconds(value);
			else if (key == "help")
				program.help = value;
			else
				UnknownKey(key);
		}

		void SetApi(ApiConfig &api, const std::string &key, const std::string &value) {
			if (key == "url") {
				if (!StartsWith(value, "https://") && !StartsWith(value, "http://"))
					throw std::runtime_error("a url starts with https:// or http://");
				if (value.find('@') != std::string::npos)
					throw std::runtime_error("no user, password or @ in a url; use key_file for a key");
				api.url = value;
			} else if (key == "method") {
				if (!std::set<std::string>{"GET", "POST", "PUT", "PATCH", "DELETE"}.count(value))
					throw std::runtime_error("method is GET, POST, PUT, PATCH or DELETE");
				api.method = value;
			} else if (key == "send") {
				if (value != "query" && value != "form" && value != "json")
					throw std::runtime_error("send is query, form or json");
				api.send = value == "query"  ? ApiConfig::Send::QUERY
				           : value == "form" ? ApiConfig::Send::FORM
				                             : ApiConfig::Send::JSON;
			} else if (key == "key_file") {
				// Not relative to the config folder: that is in a public repository.
				api.key_file = HomePath(value);
				if (api.key_file.empty() || api.key_file[0] != '/')
					throw std::runtime_error("key_file starts with / or ~/");
			} else if (key == "timeout") {
				api.timeout = Seconds(value);
			} else if (key == "help")
				api.help = value;
			else
				UnknownKey(key);
		}

		// Returns what sets the values of a section. A section replaces the one of the same name in an earlier file.
		Set OpenSection(const Agent &agent, CommandConfig &config, const std::string &header) {
			std::istringstream words(header);
			std::string kind, name, rest;
			words >> kind >> name >> rest;
			if (!name.empty() && rest.empty()) {
				if (kind == "player") {
					std::vector<std::string> &run = config.players[name] = {};
					return [&](const std::string &key, const std::string &value) {
						if (key != "run")
							UnknownKey(key);
						run = CommandWords(value);
					};
				}
				if (kind == "program") {
					ProgramConfig &program = config.programs[name] = {};
					return [&](const std::string &key, const std::string &value) { SetProgram(agent, program, key, value); };
				}
				if (kind == "api") {
					ApiConfig &api = config.apis[name] = {};
					return [&](const std::string &key, const std::string &value) { SetApi(api, key, value); };
				}
			}
			throw std::runtime_error("a section is [player TYPE], [program NAME] or [api NAME]");
		}

		void ReadInto(const Agent &agent, CommandConfig &config, const std::string &file) {
			std::istringstream text(agent.ReadFile(file));
			std::set<std::string> seen;
			Set set;
			std::string line;
			for (int number = 1; std::getline(text, line); ++number) {
				try {
					line = Trim(line);
					if (line.empty() || line[0] == '#')
						continue;
					if (line[0] == '[') {
						if (line.back() != ']')
							throw std::runtime_error("missing ]");
						if (!seen.insert(line).second)
							throw std::runtime_error(line + " is there twice");
						set = OpenSection(agent, config, line.substr(1, line.size() - 2));
						continue;
					}
					const std::size_t equals = line.find('=');
					if (equals == std::string::npos)
						throw std::runtime_error("expected NAME = VALUE");
					if (!set)
						throw std::runtime_error("a setting before the first section");
					set(Trim(line.substr(0, equals)), Trim(line.substr(equals + 1)));
				} catch (const std::exception &e) {
					throw std::runtime_error(file + " line " + std::to_string(number) + ": " + e.what());
				}
			}
		}
	} // namespace

	CommandConfig ReadCommandConfig(const Agent &agent) {
		CommandConfig config;
		ReadInto(agent, config, "commands.conf");
		const std::string local = "commands.local.conf";
		if (std::filesystem::exists(agent.Path(local)))
			ReadInto(agent, config, local);
		for (const auto &[type, run] : config.players)
			if (std::find(run.begin(), run.end(), "{file}") == run.end())
				throw std::runtime_error("[player " + type + "] needs a run setting with {file}");
		for (const auto &[name, program] : config.programs)
			if (program.run.empty())
				throw std::runtime_error("[program " + name + "] has no run setting");
		for (const auto &[name, api] : config.apis) {
			if (api.url.empty())
				throw std::runtime_error("[api " + name + "] has no url setting");
			if (!api.key_file.empty() && StartsWith(api.url, "http://") && !IsLocal(api.url))
				throw std::runtime_error("[api " + name + "] would send its key unencrypted; use https://");
		}
		return config;
	}
} // namespace bb
