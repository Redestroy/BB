#pragma once
// The face: parts with frames and animations, put together from config/face.txt, which explains the format.
#include <map>
#include <string>
#include <vector>

#include "bb/display/Image.h"

namespace bb::display {
	class Face {
	  public:
		// Throws std::runtime_error with the line of a mistake.
		Face(const std::string &text, Color color, Color background);

		Size GetSize() const { return size_; }
		bool Has(const std::string &expression) const { return expressions_.count(expression) != 0; }
		std::vector<std::string> Expressions() const;

		// The expressions to wear, each on top of those before it. Unknown ones are left out. The animations start again
		// when the list is another one than before.
		void Wear(const std::vector<std::string> &expressions, double now);
		// The face at a time, in seconds, on a clear background.
		Image Draw(double now) const;

	  private:
		struct Part {
			std::string name;
			Point at;
		};
		struct Step {
			std::string frame;
			double seconds; // 0: stays
		};
		struct Look {
			std::string animation; // or a frame; empty for nothing
			bool mirrored = false;
		};
		const Image *Frame(const std::string &animation, double age) const;

		Size size_;
		std::vector<Part> parts_;
		std::map<std::string, Image> frames_;
		std::map<std::string, std::vector<Step>> animations_;
		std::map<std::string, std::map<std::string, Look>> expressions_; // by part
		std::vector<std::string> worn_;
		std::map<std::string, Look> looks_; // what is worn, by part
		double since_ = 0;
	};
} // namespace bb::display
