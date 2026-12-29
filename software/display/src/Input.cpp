#include "Input.h"

#include <algorithm>

#include "bb/display/Font.h"

namespace bb::display {
	namespace {
		constexpr std::size_t kLongest = 4096; // characters
		constexpr std::size_t kHistory = 100;  // lines
	} // namespace

	bool Input::Press(const Key &key) {
		const auto at = [this] { return text_.begin() + static_cast<std::ptrdiff_t>(cursor_); };
		switch (key.kind) {
		case Key::Kind::TEXT:
			if (text_.size() < kLongest)
				text_.insert(at(), Characters(key.text).at(0)), ++cursor_;
			break;
		case Key::Kind::ENTER:
			return true;
		case Key::Kind::BACKSPACE:
			if (cursor_ > 0)
				--cursor_, text_.erase(at());
			break;
		case Key::Kind::DELETE:
			if (cursor_ < text_.size())
				text_.erase(at());
			break;
		case Key::Kind::LEFT:
			cursor_ -= cursor_ > 0;
			break;
		case Key::Kind::RIGHT:
			cursor_ += cursor_ < text_.size();
			break;
		case Key::Kind::HOME:
			cursor_ = 0;
			break;
		case Key::Kind::END:
			cursor_ = text_.size();
			break;
		case Key::Kind::UP:
			if (recalled_ > 0)
				Recall(recalled_ - 1);
			break;
		case Key::Kind::DOWN:
			if (recalled_ < history_.size())
				Recall(recalled_ + 1);
			break;
		default:
			break;
		}
		return false;
	}

	void Input::Recall(std::size_t at) {
		recalled_ = at;
		text_ = at < history_.size() ? Characters(history_[at]) : std::vector<char32_t>();
		cursor_ = text_.size();
	}

	std::string Input::Take() {
		const std::string line = Utf8(text_);
		if (line.find_first_not_of(' ') != std::string::npos && (history_.empty() || history_.back() != line))
			history_.push_back(line);
		if (history_.size() > kHistory)
			history_.erase(history_.begin());
		Clear();
		return line;
	}

	void Input::Clear() {
		Recall(history_.size());
	}

	std::string Input::Visible(int columns, int &cursor) const {
		const auto width = static_cast<std::size_t>(std::max(columns, 1));
		const std::size_t start = cursor_ < width ? 0 : cursor_ - width + 1;
		cursor = static_cast<int>(cursor_ - start);
		const std::size_t end = std::min(text_.size(), start + width);
		return Utf8({text_.begin() + static_cast<std::ptrdiff_t>(start), text_.begin() + static_cast<std::ptrdiff_t>(end)});
	}
} // namespace bb::display
