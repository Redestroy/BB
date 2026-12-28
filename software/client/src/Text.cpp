#include "bb/Text.h"

#include <stdexcept>

namespace bb {
	std::vector<std::string> SplitWords(std::string_view line) {
		std::vector<std::string> words;
		std::string word;
		bool in_word = false;
		char quote = 0;
		for (std::size_t i = 0; i < line.size(); ++i) {
			const char c = line[i];
			if (c == '\\' && quote != '\'') {
				if (++i == line.size())
					throw std::invalid_argument("nothing after the last \\");
				word += line[i];
				in_word = true;
			} else if (quote) {
				if (c == quote)
					quote = 0;
				else
					word += c;
			} else if (c == '"' || c == '\'') {
				quote = c;
				in_word = true;
			} else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
				if (in_word)
					words.push_back(std::move(word));
				word.clear();
				in_word = false;
			} else {
				word += c;
				in_word = true;
			}
		}
		if (quote)
			throw std::invalid_argument(std::string("missing closing ") + quote);
		if (in_word)
			words.push_back(std::move(word));
		return words;
	}

	std::string JoinWords(const std::vector<std::string> &words) {
		std::string line;
		for (const std::string &word : words) {
			if (!line.empty())
				line += ' ';
			if (!word.empty() && word.find_first_of(" \t\r\n'\"\\") == std::string::npos) {
				line += word;
				continue;
			}
			line += '"';
			for (const char c : word) {
				if (c == '"' || c == '\\')
					line += '\\';
				line += c;
			}
			line += '"';
		}
		return line;
	}

	std::string CleanLine(std::string_view text) {
		std::string line(text);
		for (char &c : line)
			if ((static_cast<unsigned char>(c) < 0x20 && c != '\t') || c == 0x7f)
				c = ' ';
		return line;
	}

	std::vector<std::string> CleanLines(std::string_view text) {
		std::vector<std::string> lines;
		while (true) {
			const std::size_t end = text.find('\n');
			std::string_view line = text.substr(0, end);
			if (!line.empty() && line.back() == '\r')
				line.remove_suffix(1);
			lines.push_back(CleanLine(line));
			if (end == std::string_view::npos)
				return lines;
			text.remove_prefix(end + 1);
			if (text.empty())
				return lines;
		}
	}
} // namespace bb
