#pragma once
// Reading JPEG pictures.
#include <cstdint>
#include <string>
#include <vector>

namespace bb {
	struct JpegSize {
		int width = 0, height = 0;
	};
	// From the start of the file, without unpacking it. Throws std::runtime_error when it is no JPEG picture, or one with more
	// than 50 million pixels.
	JpegSize ReadJpegSize(const std::string &jpeg);

	// The brightness of each pixel, row by row, from 0 to 255.
	struct GreyImage {
		int width = 0, height = 0;
		std::vector<std::uint8_t> pixels;
	};
	// Unpacks a picture, shrunk by up to 8 in each direction as long as it stays at least `least_width` wide. Shrinking while
	// unpacking saves most of the work. Throws std::runtime_error.
	GreyImage ReadGrey(const std::string &jpeg, int least_width);

	// The colour of each pixel as 0xFFRRGGBB, row by row.
	struct ColorImage {
		int width = 0, height = 0;
		std::vector<std::uint32_t> pixels;
	};
	// Unpacks a picture, as large as fits into the size. Throws std::runtime_error.
	ColorImage ReadColor(const std::string &jpeg, int most_width, int most_height);
} // namespace bb
