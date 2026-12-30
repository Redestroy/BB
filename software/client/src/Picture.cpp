#include "bb/Picture.h"

#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace bb {
	namespace {
		constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		constexpr std::size_t kInLine = 3000; // bytes; whole groups of three
	} // namespace

	std::vector<std::string> WriteShown(const ShownPicture &picture) {
		std::vector<std::string> lines{picture.caption};
		const std::string &jpeg = picture.jpeg;
		for (std::size_t i = 0; i < jpeg.size(); i += 3) {
			if (i % kInLine == 0)
				lines.emplace_back();
			std::uint32_t group = 0;
			for (std::size_t k = 0; k < 3; ++k)
				group = group << 8 | (i + k < jpeg.size() ? static_cast<unsigned char>(jpeg[i + k]) : 0U);
			for (std::size_t k = 0; k < 4; ++k)
				lines.back() += i + k > jpeg.size() ? '=' : kDigits[group >> (18 - 6 * k) & 63];
		}
		return lines;
	}

	ShownPicture ReadShown(const std::vector<std::string> &lines) {
		if (lines.empty())
			throw std::runtime_error("the agent sent no picture");
		ShownPicture picture{lines[0], {}};
		for (std::size_t line = 1; line < lines.size(); ++line) {
			std::uint32_t bits = 0;
			int count = 0;
			for (const char c : lines[line]) {
				if (c == '=')
					break;
				const std::size_t digit = kDigits.find(c);
				if (digit == std::string_view::npos)
					throw std::runtime_error("the agent sent a picture that is damaged");
				bits = (bits << 6 | static_cast<std::uint32_t>(digit)) & 0xFFFF;
				count += 6;
				if (count >= 8) {
					count -= 8;
					picture.jpeg += static_cast<char>(bits >> count & 0xFF);
				}
			}
		}
		return picture;
	}
} // namespace bb
