#pragma once
// Fonts in which every character has the same size, and the text functions that go with them. Text is UTF-8.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bb::display {
	class Font {
	  public:
		static const Font &Small(); // 10x20, bold
		static const Font &Large(); // 14x28, bold

		int Width() const { return width_; }
		int Height() const { return height_; }
		// The rows of a character from top to bottom, each with its left pixel in the bit Width() - 1. A character the font
		// does not have looks like '?'.
		const std::uint16_t *Rows(char32_t character) const;

	  private:
		Font(int width, int height) : width_(width), height_(height) {}
		int width_, height_;
	};

	// Bytes that are not UTF-8 become '?'.
	std::vector<char32_t> Characters(std::string_view text);
	std::string Utf8(const std::vector<char32_t> &characters);

	// Breaks a text into lines of at most `columns` characters: at line breaks, else between words, else inside a word.
	std::vector<std::string> Wrap(std::string_view text, int columns);
	// One line, cut with "..." when it is longer than `columns`.
	std::string Shorten(std::string_view line, int columns);
} // namespace bb::display
