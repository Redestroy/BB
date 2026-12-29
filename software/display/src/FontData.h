#pragma once
// The pixels of the fonts (FontData.cpp, made by tools/make-fonts.py).
#include <cstddef>
#include <cstdint>

namespace bb::display {
	template <int HEIGHT> struct Glyph {
		std::uint16_t code; // Unicode; the glyphs are in this order
		std::uint16_t rows[HEIGHT];
	};
	extern const Glyph<20> kSmallGlyphs[];
	extern const std::size_t kSmallCount;
	extern const Glyph<28> kLargeGlyphs[];
	extern const std::size_t kLargeCount;
} // namespace bb::display
