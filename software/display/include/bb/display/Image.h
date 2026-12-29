#pragma once
// A picture in memory and the ways to draw on it. Everything outside the picture is left out, so nothing here fails.
//
//   Image image(400, 240, kBlack);
//   image.FillRect({10, 10, 50, 20}, 0xFF00FFFF);
//   image.DrawText({10, 40}, "hello", Font::Large(), kWhite);
#include <cstdint>
#include <string_view>
#include <vector>

#include "bb/display/Font.h"

namespace bb::display {
	// 0xAARRGGBB. A pixel is either solid (AA = FF) or clear (AA = 00); nothing is blended.
	using Color = std::uint32_t;
	inline constexpr Color kClear = 0x00000000;
	inline constexpr Color kBlack = 0xFF000000;
	inline constexpr Color kWhite = 0xFFFFFFFF;

	struct Point {
		int x = 0, y = 0;
	};
	// For shapes that are enlarged before they are drawn. The pixel (x, y) covers x to x + 1 and y to y + 1.
	struct PointF {
		double x = 0, y = 0;
	};
	struct Size {
		int width = 0, height = 0;
		bool operator==(const Size &o) const { return width == o.width && height == o.height; }
		bool operator!=(const Size &o) const { return !(*this == o); }
	};
	struct Rect {
		int x = 0, y = 0, width = 0, height = 0;
	};

	// Shapes have hard edges: a pixel belongs to a shape when its middle does.
	class Image {
	  public:
		Image() = default;
		Image(int width, int height, Color fill = kClear);

		int Width() const { return size_.width; }
		int Height() const { return size_.height; }
		Size GetSize() const { return size_; }
		Rect Area() const { return {0, 0, size_.width, size_.height}; }

		Color Pixel(int x, int y) const { return Inside(x, y) ? Row(y)[x] : kClear; }
		void SetPixel(int x, int y, Color color) {
			if (Inside(x, y))
				Row(y)[x] = color;
		}
		// One row, for code that copies whole rows. y has to be inside the picture.
		Color *Row(int y) { return pixels_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(size_.width); }
		const Color *Row(int y) const {
			return pixels_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(size_.width);
		}

		void Fill(Color color);
		void FillRect(const Rect &rect, Color color);
		void DrawRect(const Rect &rect, Color color); // the outline
		void DrawLine(Point from, Point to, Color color);
		void FillEllipse(PointF middle, double radius_x, double radius_y, Color color);
		void FillPolygon(const std::vector<PointF> &corners, Color color);
		// A line through the points, with round ends and corners.
		void DrawStroke(const std::vector<PointF> &points, double thickness, Color color);

		// Copies a region of another picture, except for its clear pixels. `scale` makes every pixel a square of that many
		// pixels, and `mirrored` swaps left and right.
		void Draw(Point to, const Image &from, const Rect &region, int scale = 1, bool mirrored = false);
		void Draw(Point to, const Image &from, int scale = 1, bool mirrored = false) {
			Draw(to, from, from.Area(), scale, mirrored);
		}

		// One line of text; `at` is its top left corner. Returns the x where the next character would go.
		int DrawText(Point at, std::string_view text, const Font &font, Color color);
		// The same with an outline of `width` pixels around every character, so that it can be read on any picture.
		int DrawText(Point at, std::string_view text, const Font &font, Color color, Color outline, int width);

		bool operator==(const Image &o) const { return size_ == o.size_ && pixels_ == o.pixels_; }
		bool operator!=(const Image &o) const { return !(*this == o); }

	  private:
		bool Inside(int x, int y) const { return x >= 0 && y >= 0 && x < size_.width && y < size_.height; }

		Size size_;
		std::vector<Color> pixels_;
	};
} // namespace bb::display
