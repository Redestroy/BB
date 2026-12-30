#pragma once
// How a picture goes from the agent to a display: `look raw` prints a line with its caption, then the JPEG file in base64.
#include <string>
#include <vector>

namespace bb {
	struct ShownPicture {
		std::string caption;
		std::string jpeg;
	};

	// The most bytes in a JPEG file that fit into one answer of the agent.
	inline constexpr std::size_t kMostShown = 2'500'000;

	std::vector<std::string> WriteShown(const ShownPicture &picture);
	// Throws std::runtime_error for lines that are not from WriteShown.
	ShownPicture ReadShown(const std::vector<std::string> &lines);
} // namespace bb
