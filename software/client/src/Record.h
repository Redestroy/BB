#pragma once
// A record as a line of tab-separated fields, of which the first says what it is about, and back.
#include <cstdlib>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace bb {
	class Row {
	  public:
		explicit Row(const char *key) : text_(key) {}
		Row &Add(const std::string &value) {
			text_ += '\t';
			for (const char c : value) {
				if (c == '\\')
					text_ += "\\\\";
				else if (c == '\t')
					text_ += "\\t";
				else if (c == '\n')
					text_ += "\\n";
				else
					text_ += c;
			}
			return *this;
		}
		Row &Add(int value) { return Add(std::to_string(value)); }
		Row &Add(const std::optional<int> &value) { return Add(value ? std::to_string(*value) : std::string()); }
		Row &Add(double value) {
			std::ostringstream text; // the same in every language
			text.imbue(std::locale::classic());
			text << std::setprecision(6) << value;
			return Add(text.str());
		}
		Row &Add(const std::optional<double> &value) { return value ? Add(*value) : Add(std::string()); }
		Row &Add(bool value) { return Add(std::string(value ? "1" : "0")); }
		operator std::string() const { return text_; }

	  private:
		std::string text_;
	};

	class Fields {
	  public:
		explicit Fields(const std::string &line) {
			values_.emplace_back();
			for (std::size_t i = 0; i < line.size(); ++i) {
				if (line[i] == '\t')
					values_.emplace_back();
				else if (line[i] == '\\' && i + 1 < line.size()) {
					++i;
					values_.back() += line[i] == 't' ? '\t' : line[i] == 'n' ? '\n' : line[i];
				} else
					values_.back() += line[i];
			}
		}
		const std::string &Key() const { return values_[0]; }
		std::string Text() { return next_ < values_.size() ? values_[next_++] : std::string(); }
		int Int() { return std::atoi(Text().c_str()); }
		std::optional<int> Optional() {
			const std::string text = Text();
			return text.empty() ? std::nullopt : std::optional<int>(std::atoi(text.c_str()));
		}
		std::optional<double> Number() {
			std::istringstream text(Text());
			text.imbue(std::locale::classic());
			double value = 0;
			return text >> value ? std::optional<double>(value) : std::nullopt;
		}
		bool More() const { return next_ < values_.size(); }
		bool Bool(bool missing = false) { return next_ < values_.size() ? Text() == "1" : missing; }

	  private:
		std::vector<std::string> values_;
		std::size_t next_ = 1;
	};
} // namespace bb
