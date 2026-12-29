#include "Face.h"

#include <algorithm>
#include <cmath>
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

		Color Mix(Color a, Color b) {
			return kBlack | (((a & 0xFEFEFE) >> 1) + ((b & 0xFEFEFE) >> 1));
		}

		Image ReadFrame(const std::vector<std::string> &rows, Color color, Color background) {
			std::size_t width = 0;
			for (const std::string &row : rows)
				width = std::max(width, row.size());
			Image frame(static_cast<int>(width), static_cast<int>(rows.size()));
			for (std::size_t y = 0; y < rows.size(); ++y)
				for (std::size_t x = 0; x < rows[y].size(); ++x) {
					const char c = rows[y][x];
					if (c != '#' && c != '+' && c != '-' && c != '.')
						throw std::runtime_error(std::string("a picture is made of # + - and . but has '") + c + "'");
					frame.SetPixel(static_cast<int>(x), static_cast<int>(y),
					               c == '#'   ? color
					               : c == '+' ? Mix(color, background)
					               : c == '-' ? background
					                          : kClear);
				}
			return frame;
		}
	} // namespace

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
					size_ = {Number(words[1], 1000), Number(words[2], 1000)};
				} else if (words[0] == "part" && words.size() == 4) {
					parts_.push_back({words[1], {Number(words[2], 1000), Number(words[3], 1000)}});
				} else if (words[0] == "frame" && words.size() == 2) {
					frames_[words[1]] = ReadFrame(block(), color, background);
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
		if (size_.width == 0 || size_.height == 0)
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

	const Image *Face::Frame(const std::string &name, double age) const {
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

	Image Face::Draw(double now) const {
		Image face(size_.width, size_.height);
		for (const Part &part : parts_)
			if (const auto look = looks_.find(part.name); look != looks_.end())
				if (const Image *frame = Frame(look->second.animation, std::max(0.0, now - since_)))
					face.Draw(part.at, *frame, 1, look->second.mirrored);
		return face;
	}
} // namespace bb::display
