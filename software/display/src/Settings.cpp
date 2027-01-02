#include "Settings.h"

#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "bb/Text.h"

namespace bb::display {
	namespace {
		double Number(const std::string &text, double least, double most) {
			char *end = nullptr;
			const double value = std::strtod(text.c_str(), &end);
			if (text.empty() || *end || !(value >= least && value <= most))
				throw std::runtime_error("expected a number from " + std::to_string(static_cast<int>(least)) + " to " +
				                         std::to_string(static_cast<int>(most)) + ", not '" + text + "'");
			return value;
		}
		int Whole(const std::string &text, int least, int most) {
			return static_cast<int>(Number(text, least, most));
		}

		Size ReadSize(const std::string &text) {
			const std::size_t x = text.find('x');
			if (x == std::string::npos)
				throw std::runtime_error("expected a size such as 800x480");
			return {Whole(text.substr(0, x), 100, 4096), Whole(text.substr(x + 1), 100, 4096)};
		}

		Color ReadColor(const std::string &text) {
			if (text.size() != 7 || text[0] != '#' || text.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
				throw std::runtime_error("expected a colour such as #8FD3FF");
			return kBlack | static_cast<Color>(std::strtoul(text.c_str() + 1, nullptr, 16));
		}

		void Set(Settings &s, const std::vector<std::string> &key, const std::string &value) {
			if (key.size() > 1 && (key[0] == "face" || key[0] == "view")) {
				const std::string command = JoinWords({key.begin() + 1, key.end()});
				if (key[0] == "face")
					s.faces[command] = value;
				else {
					static const std::map<std::string, View> views{{"face", View::FACE},
					                                               {"tree", View::TREE},
					                                               {"task", View::TASK},
					                                               {"sensors", View::SENSORS},
					                                               {"processors", View::PROCESSORS},
					                                               {"world", View::WORLD},
					                                               {"actuators", View::ACTUATORS},
					                                               {"storage", View::STORAGE},
					                                               {"communication", View::COMMUNICATION}};
					const auto view = views.find(value);
					if (view == views.end())
						throw std::runtime_error(
						    "a view is tree, task, sensors, processors, world, actuators, storage, communication or face");
					s.views[command] = view->second;
				}
				return;
			}
			const std::string name = key.size() == 1 ? key[0] : "";
			if (name == "screen")
				s.screen = value;
			else if (name == "frame")
				s.display.frame = ReadSize(value);
			else if (name == "turn") {
				s.display.turn = Whole(value, 0, 270);
				if (s.display.turn % 90 != 0)
					throw std::runtime_error("turn is 0, 90, 180 or 270");
			} else if (name == "stretch") {
				if (value != "yes" && value != "no")
					throw std::runtime_error("stretch is yes or no");
				s.display.stretch = value == "yes";
			} else if (name == "color")
				s.color = ReadColor(value);
			else if (name == "background")
				s.display.background = ReadColor(value);
			else if (name == "text")
				s.text = ReadColor(value);
			else if (name == "outline")
				s.outline = ReadColor(value);
			else if (name == "console")
				s.console = ReadColor(value);
			else if (name == "warning")
				s.warning = ReadColor(value);
			else if (name == "chosen")
				s.chosen = ReadColor(value);
			else if (name == "command_time")
				s.command_time = Number(value, 0, 3600);
			else if (name == "page_time")
				s.page_time = Number(value, 1, 3600);
			else if (name == "cold")
				s.cold = Whole(value, -100, 200);
			else if (name == "hot")
				s.hot = Whole(value, -100, 200);
			else if (name == "battery")
				s.battery = Whole(value, 0, 100);
			else if (name == "memory") {
				const std::vector<std::string> levels = SplitWords(value);
				if (levels.size() != s.memory.size())
					throw std::runtime_error("memory needs three numbers");
				for (std::size_t i = 0; i < levels.size(); ++i)
					s.memory[i] = Whole(levels[i], 0, 100);
			} else
				throw std::runtime_error("unknown setting '" + JoinWords(key) + "'");
		}
	} // namespace

	void Settings::Read(const std::string &text, const std::string &name) {
		std::istringstream lines(text);
		int number = 0;
		for (std::string line; std::getline(lines, line);) {
			++number;
			try {
				const std::size_t start = line.find_first_not_of(" \t\r");
				if (start == std::string::npos || line[start] == '#')
					continue;
				const std::size_t equals = line.find('=');
				if (equals == std::string::npos)
					throw std::runtime_error("expected NAME = VALUE");
				const std::size_t from = line.find_first_not_of(" \t\r", equals + 1);
				if (from == std::string::npos)
					throw std::runtime_error("no value");
				Set(*this, SplitWords(line.substr(0, equals)), line.substr(from, line.find_last_not_of(" \t\r") - from + 1));
			} catch (const std::exception &e) {
				throw std::runtime_error(name + " line " + std::to_string(number) + ": " + e.what());
			}
		}
	}
} // namespace bb::display
