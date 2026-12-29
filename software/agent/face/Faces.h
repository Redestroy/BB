#pragma once
#include <string>
#include <vector>

namespace bb {
	class Agent;

	// The expressions in face.txt, which `emote` takes. Throws std::runtime_error when the file cannot be read.
	std::vector<std::string> FaceNames(const Agent &agent);
} // namespace bb
