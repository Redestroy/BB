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

		bool Has(const std::string &expression) const { return expressions_.count(expression) != 0; }
		std::vector<std::string> Expressions() const;

		// The expressions to wear, each on top of those before it. Unknown ones are left out. The animations start again
		// when the list is another one than before.
		void Wear(const std::vector<std::string> &expressions, double now);
		// What Draw would draw. As long as it is the same, so is the face.
		std::vector<const void *> Shown(double now) const;
		// Draws the face at a time, in seconds, as large as fits and in the middle of the area.
		void Draw(Image &image, const Rect &area, double now) const;

	  private:
		struct Part {
			std::string name;
			double x, y, width;
		};
		struct Shape {
			enum class Kind { ELLIPSE, POLYGON, LINE, ROUND } kind; // ROUND: a polygon and a line around it
			Color color;
			std::vector<PointF> points; // for an ellipse the middle and the radii
			double thickness = 0;
		};
		using Frame = std::vector<Shape>;
		struct Step {
			std::string frame;
			double seconds; // 0: stays
		};
		struct Look {
			std::string animation; // or a frame; empty for nothing
			bool mirrored = false;
		};
		static Shape ReadShape(const std::string &line, Color color, Color background);
		const Frame *FrameAt(const std::string &animation, double age) const;
		const Frame *FrameOf(const Part &part, double now) const; // or null

		double width_ = 0, height_ = 0;
		std::vector<Part> parts_;
		std::map<std::string, Frame> frames_;
		std::map<std::string, std::vector<Step>> animations_;
		std::map<std::string, std::map<std::string, Look>> expressions_; // by part
		std::vector<std::string> worn_;
		std::map<std::string, Look> looks_; // what is worn, by part
		double since_ = 0;
	};
} // namespace bb::display
