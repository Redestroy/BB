#pragma once
// Command line text: splitting, quoting and cleaning.
#include <string>
#include <string_view>
#include <vector>

namespace bb {
	// Splits a command line into words. Spaces separate; '...' and "..." group; \ takes the next character as it is
	// (not inside '...'). Throws std::invalid_argument for an unfinished quote or escape.
	std::vector<std::string> SplitWords(std::string_view line);
	// The words as one line that SplitWords gives back unchanged.
	std::string JoinWords(const std::vector<std::string> &words);

	// One line that is safe to print on a terminal: control characters, except tabs, become spaces.
	std::string CleanLine(std::string_view text);
	// CleanLine for each line of a text.
	std::vector<std::string> CleanLines(std::string_view text);
} // namespace bb
