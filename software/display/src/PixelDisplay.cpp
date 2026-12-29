#include "bb/display/PixelDisplay.h"

#include <algorithm>
#include <stdexcept>

namespace bb::display {
	namespace {
		// Which of `from` pixels each of `to` pixels shows, when `from` becomes `size` pixels in the middle.
		std::vector<int> Spread(int from, int size, int to) {
			std::vector<int> source(static_cast<std::size_t>(to), -1);
			const int start = (to - size) / 2;
			for (int i = 0; i < size; ++i)
				source[static_cast<std::size_t>(start + i)] = static_cast<int>(static_cast<long>(i) * from / size);
			return source;
		}
	} // namespace

	PixelDisplay::PixelDisplay(std::unique_ptr<ScreenPort> port, const DisplayOptions &options)
	    : port_(std::move(port)), options_(options) {
		const Size frame = options_.frame, screen = port_->GetSize();
		if (frame.width <= 0 || frame.height <= 0 || screen.width <= 0 || screen.height <= 0)
			throw std::invalid_argument("a display needs a size");
		if (options_.turn % 90 != 0 || options_.turn < 0 || options_.turn > 270)
			throw std::invalid_argument("a display can be turned by 0, 90, 180 or 270 degrees");
		const bool sideways = options_.turn % 180 != 0;
		frame_ = sideways ? Image(frame.height, frame.width) : Image(frame.width, frame.height);
		shown_ = frame_;
		picture_ = Image(screen.width, screen.height, options_.background);

		const int whole = std::min(screen.width / frame_.Width(), screen.height / frame_.Height());
		Size size{frame_.Width() * whole, frame_.Height() * whole};
		if (options_.stretch || whole == 0) {
			const bool by_width =
			    static_cast<long>(screen.width) * frame_.Height() <= static_cast<long>(screen.height) * frame_.Width();
			size = by_width ? Size{screen.width, std::max(1, frame_.Height() * screen.width / frame_.Width())}
			                : Size{std::max(1, frame_.Width() * screen.height / frame_.Height()), screen.height};
		}
		column_of_ = Spread(frame_.Width(), size.width, screen.width);
		row_of_ = Spread(frame_.Height(), size.height, screen.height);
	}

	Image &PixelDisplay::Layer(int level) {
		touched_ = true;
		return layers_.try_emplace(level, options_.frame.width, options_.frame.height).first->second;
	}

	void PixelDisplay::Compose() {
		frame_.Fill(options_.background);
		const int right = frame_.Width() - 1, bottom = frame_.Height() - 1;
		for (const auto &entry : layers_)
			for (int y = 0; y < entry.second.Height(); ++y) {
				const Color *row = entry.second.Row(y);
				for (int x = 0; x < entry.second.Width(); ++x) {
					if (row[x] == kClear)
						continue;
					switch (options_.turn) {
					case 0:
						frame_.Row(y)[x] = row[x];
						break;
					case 90:
						frame_.Row(x)[right - y] = row[x];
						break;
					case 180:
						frame_.Row(bottom - y)[right - x] = row[x];
						break;
					default:
						frame_.Row(bottom - x)[y] = row[x];
					}
				}
			}
	}

	void PixelDisplay::Show() {
		if (!port_->Ready()) {
			all_ = true;
			return;
		}
		if (!touched_ && !all_)
			return;
		touched_ = false;
		Compose();
		int first = -1, last = -1;
		for (int y = 0; y < picture_.Height(); ++y) {
			const int from = row_of_[static_cast<std::size_t>(y)];
			if (!all_ && (from < 0 || std::equal(frame_.Row(from), frame_.Row(from) + frame_.Width(), shown_.Row(from))))
				continue;
			if (first < 0)
				first = y;
			last = y;
		}
		if (first < 0)
			return;
		Resize(first, last - first + 1);
		port_->Write(picture_, first, last - first + 1);
		std::swap(shown_, frame_);
		all_ = false;
	}

	void PixelDisplay::Resize(int first, int rows) {
		for (int y = first; y < first + rows; ++y) {
			const int from = row_of_[static_cast<std::size_t>(y)];
			Color *row = picture_.Row(y);
			if (from < 0)
				continue; // stays the background
			if (y > first && from == row_of_[static_cast<std::size_t>(y - 1)]) {
				std::copy(picture_.Row(y - 1), picture_.Row(y - 1) + picture_.Width(), row);
				continue;
			}
			const Color *source = frame_.Row(from);
			for (int x = 0; x < picture_.Width(); ++x)
				if (const int column = column_of_[static_cast<std::size_t>(x)]; column >= 0)
					row[x] = source[column];
		}
	}
} // namespace bb::display
