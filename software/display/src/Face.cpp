#include "Face.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

#include "bb/Text.h"

namespace bb::display {
	namespace {
		int Number(const std::string &text, int most) {
			if (text.empty() || text.size() > 7 || text.find_first_not_of("0123456789") != std::string::npos ||
			    std::stoi(text) > most)
				throw std::runtime_error("expected a number up to " + std::to_string(most) + ", not '" + text + "'");
			return std::stoi(text);
		}

		double Coordinate(const std::string &text) {
			char *end = nullptr;
			const double value = std::strtod(text.c_str(), &end);
			if (text.empty() || *end || !(std::abs(value) <= 10000))
				throw std::runtime_error("expected a number, not '" + text + "'");
			return value;
		}

		Color ReadColor(const std::string &name, Color color, Color background) {
			if (name == "face")
				return color;
			if (name == "back")
				return background;
			if (name.size() == 7 && name[0] == '#' && name.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos)
				return kBlack | static_cast<Color>(std::strtoul(name.c_str() + 1, nullptr, 16));
			throw std::runtime_error("a colour is face, back or such as #FFFFFF, not '" + name + "'");
		}
	} // namespace

	Face::Shape Face::ReadShape(const std::string &line, Color color, Color background) {
		const std::vector<std::string> words = SplitWords(line);
		if (words.size() < 2)
			throw std::runtime_error("cannot read '" + line + "'");
		Shape shape{Shape::Kind::POLYGON, ReadColor(words[1], color, background), {}};
		std::vector<double> n;
		for (std::size_t i = 2; i < words.size(); ++i)
			n.push_back(Coordinate(words[i]));
		if (words[0] == "ellipse" && n.size() == 4) {
			shape.kind = Shape::Kind::ELLIPSE;
			shape.points = {{n[0], n[1]}, {n[2], n[3]}};
		} else if (words[0] == "box" && n.size() == 4) {
			shape.points = {{n[0], n[1]}, {n[0] + n[2], n[1]}, {n[0] + n[2], n[1] + n[3]}, {n[0], n[1] + n[3]}};
		} else if (words[0] == "polygon" && n.size() >= 6 && n.size() % 2 == 0) {
			for (std::size_t i = 0; i < n.size(); i += 2)
				shape.points.push_back({n[i], n[i + 1]});
		} else if (words[0] == "round" && n.size() >= 7 && n.size() % 2 == 1) {
			shape.kind = Shape::Kind::ROUND;
			shape.thickness = 2 * n[0];
			for (std::size_t i = 1; i < n.size(); i += 2)
				shape.points.push_back({n[i], n[i + 1]});
			shape.points.push_back(shape.points[0]); // once around
		} else if (words[0] == "line" && n.size() >= 5 && n.size() % 2 == 1) {
			shape.kind = Shape::Kind::LINE;
			shape.thickness = n[0];
			for (std::size_t i = 1; i < n.size(); i += 2)
				shape.points.push_back({n[i], n[i + 1]});
		} else if (words[0] == "curve" && n.size() == 7) {
			// Leaves the first point towards the second one, and arrives at the third one from there.
			shape.kind = Shape::Kind::LINE;
			shape.thickness = n[0];
			constexpr int kPieces = 24;
			for (int i = 0; i <= kPieces; ++i) {
				const double t = static_cast<double>(i) / kPieces, a = (1 - t) * (1 - t), b = 2 * t * (1 - t), c = t * t;
				shape.points.push_back({a * n[1] + b * n[3] + c * n[5], a * n[2] + b * n[4] + c * n[6]});
			}
		} else
			throw std::runtime_error("cannot read '" + line + "'");
		return shape;
	}

	Face::Face(const std::string &text, Color color, Color background) {
		std::vector<std::string> lines = CleanLines(text);
		lines.emplace_back(); // ends the last block
		std::size_t at = 0;
		// The lines of a block, up to the empty line.
		const auto block = [&] {
			std::vector<std::string> body;
			while (++at < lines.size() && lines[at].find_first_not_of(" \t") != std::string::npos)
				body.push_back(lines[at]);
			if (body.empty())
				throw std::runtime_error("nothing in it");
			return body;
		};
		const auto known = [this](const std::string &name) {
			if (!frames_.count(name) && !animations_.count(name))
				throw std::runtime_error("no frame or animation '" + name + "' above");
		};
		for (; at < lines.size(); ++at) {
			const std::size_t start = at;
			try {
				const std::size_t text_start = lines[at].find_first_not_of(" \t");
				if (text_start == std::string::npos || lines[at][text_start] == '#')
					continue;
				const std::vector<std::string> words = SplitWords(lines[at]);
				if (words[0] == "size" && words.size() == 3) {
					width_ = Number(words[1], 10000);
					height_ = Number(words[2], 10000);
				} else if (words[0] == "part" && words.size() == 5) {
					parts_.push_back({words[1], Coordinate(words[2]), Coordinate(words[3]), Coordinate(words[4])});
				} else if (words[0] == "frame" && words.size() == 2) {
					Frame frame;
					for (const std::string &line : block())
						frame.push_back(ReadShape(line, color, background));
					frames_[words[1]] = frame;
				} else if (words[0] == "animation" && words.size() == 2) {
					std::vector<Step> steps;
					for (const std::string &line : block()) {
						const std::vector<std::string> step = SplitWords(line);
						if (step.size() != 2 || !frames_.count(step[0]))
							throw std::runtime_error("expected a frame from above and milliseconds, not '" + line + "'");
						steps.push_back({step[0], Number(step[1], 3600000) / 1000.0});
					}
					animations_[words[1]] = steps;
				} else if (words[0] == "expression" && words.size() == 2) {
					std::map<std::string, Look> looks;
					for (const std::string &line : block()) {
						const std::vector<std::string> look = SplitWords(line);
						if (look.size() < 2 || look.size() > 3 || (look.size() == 3 && look[2] != "mirrored"))
							throw std::runtime_error("expected PART ANIMATION [mirrored], not '" + line + "'");
						if (std::none_of(parts_.begin(), parts_.end(), [&](const Part &p) { return p.name == look[0]; }))
							throw std::runtime_error("no part '" + look[0] + "' above");
						if (look[1] != "none")
							known(look[1]);
						looks[look[0]] = {look[1] == "none" ? "" : look[1], look.size() == 3};
					}
					expressions_[words[1]] = looks;
				} else
					throw std::runtime_error("cannot read '" + lines[start] + "'");
			} catch (const std::exception &e) {
				throw std::runtime_error("face.txt line " + std::to_string(start + 1) + ": " + e.what());
			}
		}
		if (width_ <= 0 || height_ <= 0)
			throw std::runtime_error("face.txt: no size");
		if (!Has("idle"))
			throw std::runtime_error("face.txt: no expression idle");
	}

	std::vector<std::string> Face::Expressions() const {
		std::vector<std::string> names;
		for (const auto &entry : expressions_)
			names.push_back(entry.first);
		return names;
	}

	void Face::Wear(const std::vector<std::string> &expressions, double now) {
		if (expressions == worn_)
			return;
		worn_ = expressions;
		since_ = now;
		looks_.clear();
		for (const std::string &name : expressions)
			if (const auto found = expressions_.find(name); found != expressions_.end())
				for (const auto &[part, look] : found->second)
					looks_[part] = look;
	}

	const Face::Frame *Face::FrameAt(const std::string &name, double age) const {
		const auto animation = animations_.find(name);
		if (animation == animations_.end()) {
			const auto frame = frames_.find(name);
			return frame == frames_.end() ? nullptr : &frame->second;
		}
		double length = 0;
		bool stays = false;
		for (const Step &step : animation->second) {
			length += step.seconds;
			stays |= step.seconds == 0;
		}
		if (!stays)
			age = std::fmod(age, length);
		const Step *current = &animation->second.back();
		for (const Step &step : animation->second) {
			current = &step;
			if (step.seconds == 0 || age < step.seconds)
				break;
			age -= step.seconds;
		}
		return &frames_.at(current->frame);
	}

	const Face::Frame *Face::FrameOf(const Part &part, double now) const {
		const auto look = looks_.find(part.name);
		return look == looks_.end() ? nullptr : FrameAt(look->second.animation, std::max(0.0, now - since_));
	}

	std::vector<const void *> Face::Shown(double now) const {
		std::vector<const void *> shown;
		for (const Part &part : parts_) {
			const auto look = looks_.find(part.name);
			shown.push_back(FrameOf(part, now));
			shown.push_back(look != looks_.end() && look->second.mirrored ? &look->second : nullptr);
		}
		return shown;
	}

	void Face::Draw(Image &image, const Rect &area, double now) const {
		const double scale = std::min(area.width / width_, area.height / height_);
		const double left = area.x + (area.width - width_ * scale) / 2, top = area.y + (area.height - height_ * scale) / 2;
		for (const Part &part : parts_) {
			const Frame *frame = FrameOf(part, now);
			if (!frame)
				continue;
			const bool mirrored = looks_.at(part.name).mirrored;
			const auto place = [&](PointF p) {
				const double x = mirrored ? part.width - p.x : p.x;
				return PointF{left + (part.x + x) * scale, top + (part.y + p.y) * scale};
			};
			for (const Shape &shape : *frame) {
				if (shape.kind == Shape::Kind::ELLIPSE) {
					image.FillEllipse(place(shape.points[0]), shape.points[1].x * scale, shape.points[1].y * scale, shape.color);
					continue;
				}
				std::vector<PointF> points;
				for (const PointF &point : shape.points)
					points.push_back(place(point));
				if (shape.kind != Shape::Kind::LINE)
					image.FillPolygon(points, shape.color);
				if (shape.kind != Shape::Kind::POLYGON)
					image.DrawStroke(points, shape.thickness * scale, shape.color);
			}
		}
	}
} // namespace bb::display
