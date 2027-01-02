#include "Listing.h"

#include <algorithm>
#include <iomanip>
#include <locale>
#include <sstream>

namespace bb {
	std::string Decimal(double value, int digits) {
		std::ostringstream text;
		text.imbue(std::locale::classic());
		text << std::fixed << std::setprecision(digits) << value;
		return text.str();
	}

	std::string Join(const std::vector<std::string> &words, const std::string &between) {
		std::string text;
		for (const std::string &word : words)
			text += (text.empty() ? "" : between) + word;
		return text;
	}

	std::string Ago(double seconds) {
		return Decimal(std::max(0.0, seconds), seconds < 10 ? 1 : 0) + " s ago";
	}

	// Columns that are as wide as they have to be. The last one of a row may be longer.
	void PrintTable(const std::vector<std::vector<std::string>> &rows, const Print &print) {
		std::vector<std::size_t> widths;
		for (const auto &row : rows)
			for (std::size_t i = 0; i + 1 < row.size(); ++i) {
				widths.resize(std::max(widths.size(), i + 1));
				widths[i] = std::max(widths[i], row[i].size());
			}
		for (const auto &row : rows) {
			std::string line;
			for (std::size_t i = 0; i < row.size(); ++i)
				line += row[i] + (i + 1 < row.size() ? std::string(widths[i] + 2 - row[i].size(), ' ') : "");
			print(line.substr(0, line.find_last_not_of(' ') + 1));
		}
	}

	// The answer to a command: for people, or for programs when `raw`.
	Result Answer(const Call &call, bool raw, const Awareness &awareness, const std::vector<std::vector<std::string>> &rows,
	              const std::string &message) {
		if (!raw)
			PrintTable(rows, call.print);
		else
			for (const std::string &line : WriteAwareness(awareness))
				call.print(line);
		return Result::Ok(message);
	}

	Result Answer(const Call &call, bool raw, const std::vector<Detail> &details) {
		std::vector<std::vector<std::string>> rows;
		for (const Detail &detail : details)
			rows.push_back({detail.name, detail.value});
		Awareness awareness;
		awareness.details = details;
		return Answer(call, raw, awareness, rows);
	}
} // namespace bb
