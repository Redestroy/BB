#include "bb/display/Image.h"

#include <algorithm>
#include <cstdlib>

namespace bb::display {
	Image::Image(int width, int height, Color fill)
	    : size_{std::max(width, 0), std::max(height, 0)},
	      pixels_(static_cast<std::size_t>(size_.width) * static_cast<std::size_t>(size_.height), fill) {}

	void Image::Fill(Color color) {
		std::fill(pixels_.begin(), pixels_.end(), color);
	}

	void Image::FillRect(const Rect &r, Color color) {
		const int left = std::max(r.x, 0), right = std::min(r.x + r.width, size_.width);
		const int bottom = std::min(r.y + r.height, size_.height);
		if (left >= right)
			return;
		for (int y = std::max(r.y, 0); y < bottom; ++y)
			std::fill(Row(y) + left, Row(y) + right, color);
	}

	void Image::DrawRect(const Rect &r, Color color) {
		FillRect({r.x, r.y, r.width, 1}, color);
		FillRect({r.x, r.y + r.height - 1, r.width, 1}, color);
		FillRect({r.x, r.y, 1, r.height}, color);
		FillRect({r.x + r.width - 1, r.y, 1, r.height}, color);
	}

	void Image::DrawLine(Point from, Point to, Color color) {
		const int dx = std::abs(to.x - from.x), dy = -std::abs(to.y - from.y);
		const int step_x = from.x < to.x ? 1 : -1, step_y = from.y < to.y ? 1 : -1;
		for (int error = dx + dy;;) {
			SetPixel(from.x, from.y, color);
			if (from.x == to.x && from.y == to.y)
				return;
			const int twice = 2 * error;
			if (twice >= dy)
				error += dy, from.x += step_x;
			if (twice <= dx)
				error += dx, from.y += step_y;
		}
	}

	void Image::Draw(Point to, const Image &from, const Rect &region, int scale, bool mirrored) {
		for (int y = 0; y < region.height; ++y)
			for (int x = 0; x < region.width; ++x) {
				const Color color = from.Pixel(region.x + (mirrored ? region.width - 1 - x : x), region.y + y);
				if (color == kClear)
					continue;
				if (scale == 1)
					SetPixel(to.x + x, to.y + y, color);
				else
					FillRect({to.x + x * scale, to.y + y * scale, scale, scale}, color);
			}
	}

	int Image::DrawText(Point at, std::string_view text, const Font &font, Color color) {
		for (const char32_t character : Characters(text)) {
			const std::uint8_t *rows = font.Rows(character);
			for (int y = 0; y < font.Height(); ++y)
				for (int x = 0; x < font.Width(); ++x)
					if (rows[y] >> (font.Width() - 1 - x) & 1)
						SetPixel(at.x + x, at.y + y, color);
			at.x += font.Width();
		}
		return at.x;
	}
} // namespace bb::display
