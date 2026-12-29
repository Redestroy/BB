#pragma once
// A line of text that is being typed, with a cursor and the lines before it.
#include <string>
#include <vector>

#include "Keyboard.h"

namespace bb::display {
	class Input {
	  public:
		// Uses a key. Returns true for Enter; Take then gives the line and starts a new one.
		bool Press(const Key &key);
		std::string Take();
		void Clear();

		bool Empty() const { return text_.empty(); }
		// The part of the line around the cursor that fits `columns` characters, and the column of the cursor in it.
		std::string Visible(int columns, int &cursor) const;

	  private:
		void Recall(std::size_t at);

		std::vector<char32_t> text_;
		std::size_t cursor_ = 0;
		std::vector<std::string> history_;
		std::size_t recalled_ = 0; // which line of the history is shown; its size for the new one
	};
} // namespace bb::display
