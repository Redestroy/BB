#include "bb/display/Image.h"

#include <algorithm>
#include <cmath>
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

	void Image::FillEllipse(PointF middle, double radius_x, double radius_y, Color color) {
		if (radius_x <= 0 || radius_y <= 0)
			return;
		const int bottom = std::min(static_cast<int>(std::ceil(middle.y + radius_y)), size_.height);
		for (int y = std::max(static_cast<int>(std::floor(middle.y - radius_y)), 0); y < bottom; ++y) {
			const double part = (y + 0.5 - middle.y) / radius_y;
			if (part * part > 1)
				continue;
			const double half = radius_x * std::sqrt(1 - part * part);
			const int left = static_cast<int>(std::ceil(middle.x - half - 0.5));
			FillRect({left, y, static_cast<int>(std::ceil(middle.x + half - 0.5)) - left, 1}, color);
		}
	}

	void Image::FillPolygon(const std::vector<PointF> &corners, Color color) {
		if (corners.size() < 3)
			return;
		const auto range = std::minmax_element(corners.begin(), corners.end(), [](PointF a, PointF b) { return a.y < b.y; });
		const int bottom = std::min(static_cast<int>(std::ceil(range.second->y)), size_.height);
		std::vector<double> crossings;
		for (int y = std::max(static_cast<int>(std::floor(range.first->y)), 0); y < bottom; ++y) {
			const double at = y + 0.5;
			crossings.clear();
			for (std::size_t i = 0; i < corners.size(); ++i) {
				const PointF a = corners[i], b = corners[(i + 1) % corners.size()];
				if ((a.y <= at) != (b.y <= at))
					crossings.push_back(a.x + (at - a.y) / (b.y - a.y) * (b.x - a.x));
			}
			std::sort(crossings.begin(), crossings.end());
			for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {
				const int left = static_cast<int>(std::ceil(crossings[i] - 0.5));
				FillRect({left, y, static_cast<int>(std::ceil(crossings[i + 1] - 0.5)) - left, 1}, color);
			}
		}
	}

	void Image::DrawStroke(const std::vector<PointF> &points, double thickness, Color color) {
		const double radius = thickness / 2;
		for (std::size_t i = 0; i < points.size(); ++i) {
			const PointF a = points[i];
			FillEllipse(a, radius, radius, color);
			if (i + 1 == points.size())
				return;
			const PointF b = points[i + 1];
			const double length = std::hypot(b.x - a.x, b.y - a.y);
			if (length == 0)
				continue;
			const double x = (a.y - b.y) / length * radius, y = (b.x - a.x) / length * radius; // across the line
			FillPolygon({{a.x + x, a.y + y}, {b.x + x, b.y + y}, {b.x - x, b.y - y}, {a.x - x, a.y - y}}, color);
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
			const std::uint16_t *rows = font.Rows(character);
			for (int y = 0; y < font.Height(); ++y)
				for (int x = 0; x < font.Width(); ++x)
					if (rows[y] >> (font.Width() - 1 - x) & 1)
						SetPixel(at.x + x, at.y + y, color);
			at.x += font.Width();
		}
		return at.x;
	}

	int Image::DrawText(Point at, std::string_view text, const Font &font, Color color, Color outline, int width) {
		for (int y = -width; y <= width; ++y)
			for (int x = -width; x <= width; ++x)
				if ((x || y) && x * x + y * y <= width * width + 1)
					DrawText({at.x + x, at.y + y}, text, font, outline);
		return DrawText(at, text, font, color);
	}
} // namespace bb::display
