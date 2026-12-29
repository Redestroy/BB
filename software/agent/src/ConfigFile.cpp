#include "bb/ConfigFile.h"

#include <set>
#include <sstream>
#include <stdexcept>

#include "bb/Agent.h"

namespace bb {
	namespace {
		std::string Trim(const std::string &text) {
			const char *const space = " \t\r";
			const std::size_t start = text.find_first_not_of(space);
			return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(space) - start + 1);
		}
	} // namespace

	void ReadConfigFile(const Agent &agent, const std::string &file,
	                    const std::function<SetValue(const std::string &header)> &open) {
		std::istringstream text(agent.ReadFile(file));
		std::set<std::string> seen;
		SetValue set;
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
					set = open(line.substr(1, line.size() - 2));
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
} // namespace bb
