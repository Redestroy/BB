#pragma once
// How the commands for the pages of the display print what they know.
#include <string>
#include <vector>

#include "bb/Awareness.h"
#include "bb/Command.h"

namespace bb {
	std::string Decimal(double value, int digits);
	std::string Join(const std::vector<std::string> &words, const std::string &between = ", ");
	std::string Ago(double seconds);

	// Columns that are as wide as they have to be. The last one of a row may be longer.
	void PrintTable(const std::vector<std::vector<std::string>> &rows, const Print &print);

	// The answer to a command: for people, or for programs when `raw`.
	Result Answer(const Call &call, bool raw, const Awareness &awareness, const std::vector<std::vector<std::string>> &rows,
	              const std::string &message = {});
	Result Answer(const Call &call, bool raw, const std::vector<Detail> &details);
} // namespace bb
