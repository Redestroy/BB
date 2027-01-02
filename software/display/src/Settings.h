#pragma once
// config/display.conf, which explains every setting.
#include <array>
#include <map>
#include <string>

#include "bb/display/PixelDisplay.h"

namespace bb::display {
	enum class View { FACE, TREE, TASK, PICTURE, SENSORS, PROCESSORS, WORLD, ACTUATORS, STORAGE, COMMUNICATION };

	// Three quarters as bright.
	inline Color Dim(Color color) {
		return kBlack | ((color >> 1 & 0x7F7F7F) + (color >> 2 & 0x3F3F3F));
	}

	struct Settings {
		std::string screen = "framebuffer /dev/fb0";
		DisplayOptions display{{800, 480}};
		Color color = kWhite; // of the face
		Color text = kWhite, outline = kBlack, console = kBlack;
		Color warning = 0xFFFFC857, chosen = 0xFF1C3A7A; // on the pages: what is wrong, and behind the chosen line
		double command_time = 3, page_time = 4;          // s
		int cold = 15, hot = 70;                         // degrees Celsius
		std::array<int, 3> memory{40, 25, 10};           // percent
		int battery = 20;                                // percent
		std::map<std::string, std::string> faces;        // command name -> expression
		std::map<std::string, View> views;               // command name -> view

		// Takes the settings in a text over those already here. Throws std::runtime_error with `name` and the line.
		void Read(const std::string &text, const std::string &name);
	};

	// What a table of commands says about a command line: the entry with the most words that the line starts with, or null.
	template <class T> const T *FindCommand(const std::map<std::string, T> &table, const std::string &line) {
		const T *found = nullptr;
		std::size_t length = 0;
		for (const auto &[name, value] : table)
			if (name.size() > length && line.compare(0, name.size(), name) == 0 &&
			    (line.size() == name.size() || line[name.size()] == ' ')) {
				found = &value;
				length = name.size();
			}
		return found;
	}
} // namespace bb::display
