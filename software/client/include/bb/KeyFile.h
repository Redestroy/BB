#pragma once
// Files that hold a key for a service: HTTP header lines, such as "Authorization: Bearer KEY".
#include <string>
#include <utility>
#include <vector>

namespace bb {
	// The headers as names and values. Checks the file as ssh does: only its owner may read it. Throws
	// std::runtime_error, never with the content in the message.
	std::vector<std::pair<std::string, std::string>> ReadKeyFile(const std::string &path);
} // namespace bb
