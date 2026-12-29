#include "bb/display/Font.h"

#include <algorithm>

#include "FontData.h"

namespace bb::display {
	namespace {
		template <int HEIGHT> const std::uint16_t *Find(const Glyph<HEIGHT> *glyphs, std::size_t count, char32_t character) {
			const auto *end = glyphs + count;
			const auto *found =
			    std::lower_bound(glyphs, end, character, [](const Glyph<HEIGHT> &g, char32_t c) { return g.code < c; });
			return found != end && found->code == character ? found->rows : nullptr;
		}
	} // namespace

	const Font &Font::Small() {
		static const Font font(10, 20);
		return font;
	}
	const Font &Font::Large() {
		static const Font font(14, 28);
		return font;
	}

	const std::uint16_t *Font::Rows(char32_t character) const {
		const auto find = [this](char32_t c) {
			return width_ == 10 ? Find(kSmallGlyphs, kSmallCount, c) : Find(kLargeGlyphs, kLargeCount, c);
		};
		const std::uint16_t *rows = find(character);
		return rows ? rows : find('?');
	}

	std::vector<char32_t> Characters(std::string_view text) {
		std::vector<char32_t> characters;
		for (std::size_t i = 0; i < text.size();) {
			const auto byte = static_cast<unsigned char>(text[i]);
			const std::size_t size = byte < 0x80 ? 1 : byte >> 5 == 6 ? 2 : byte >> 4 == 14 ? 3 : byte >> 3 == 30 ? 4 : 0;
			char32_t character = size == 1 ? byte : size ? byte & (0x7F >> size) : 0;
			bool good = size > 0 && i + size <= text.size();
			for (std::size_t k = 1; good && k < size; ++k) {
				const auto next = static_cast<unsigned char>(text[i + k]);
				good = next >> 6 == 2;
				character = character << 6 | (next & 0x3F);
			}
			characters.push_back(good ? character : U'?');
			i += good ? size : 1;
		}
		return characters;
	}

	std::string Utf8(const std::vector<char32_t> &characters) {
		std::string text;
		for (const char32_t c : characters) {
			if (c < 0x80) {
				text += static_cast<char>(c);
				continue;
			}
			const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
			text += static_cast<char>((more == 1 ? 0xC0 : more == 2 ? 0xE0 : 0xF0) | c >> (6 * more));
			for (int i = more - 1; i >= 0; --i)
				text += static_cast<char>(0x80 | (c >> (6 * i) & 0x3F));
		}
		return text;
	}

	std::vector<std::string> Wrap(std::string_view text, int columns) {
		const auto width = static_cast<std::size_t>(std::max(columns, 1));
		std::vector<std::string> lines;
		std::vector<char32_t> line;
		const auto finish = [&](std::size_t end) {
			lines.push_back(Utf8({line.begin(), line.begin() + static_cast<std::ptrdiff_t>(end)}));
			line.erase(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(end));
		};
		for (const char32_t c : Characters(text)) {
			if (c == '\n') {
				finish(line.size());
				continue;
			}
			line.push_back(c == '\t' ? U' ' : c);
			if (line.size() <= width)
				continue;
			std::size_t space = width;
			while (space > 0 && line[space] != ' ')
				--space;
			// A line that starts with spaces, such as a list, is not broken inside them.
			const bool words = std::any_of(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(space),
			                               [](char32_t before) { return before != ' '; });
			finish(words ? space : width);
			if (words)
				line.erase(line.begin()); // the space
		}
		finish(line.size());
		return lines;
	}

	std::string Shorten(std::string_view line, int columns) {
		std::vector<char32_t> characters = Characters(line);
		const auto width = static_cast<std::size_t>(std::max(columns, 0));
		if (characters.size() <= width)
			return std::string(line);
		characters.resize(width);
		for (std::size_t i = width - std::min<std::size_t>(width, 3); i < width; ++i)
			characters[i] = '.';
		return Utf8(characters);
	}
} // namespace bb::display
