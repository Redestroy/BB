#pragma once
// Keys from the terminal that the display program was started in: a text console on the monitor, or SSH.
#include <optional>
#include <string>
#include <string_view>
#include <termios.h>
#include <vector>

namespace bb::display {
	struct Key {
		enum class Kind {
			TEXT,
			ENTER,
			BACKSPACE,
			DELETE,
			LEFT,
			RIGHT,
			UP,
			DOWN,
			HOME,
			END,
			PAGE_UP,
			PAGE_DOWN,
			ESCAPE,
			LISTEN, // F1
			CANCEL, // Ctrl-C
			QUIT,   // Ctrl-Q
		};
		Kind kind = Kind::TEXT;
		std::string text; // for TEXT: one character
	};

	// Turns what a terminal sends into keys. A character or key that arrives in two pieces is put together.
	class KeyDecoder {
	  public:
		std::vector<Key> Feed(std::string_view bytes);

	  private:
		std::string waiting_;
	};

	// Standard input without line editing and echo, until this ends.
	class Terminal {
	  public:
		Terminal();
		~Terminal();
		Terminal(const Terminal &) = delete;
		Terminal &operator=(const Terminal &) = delete;

		// -1 when there is nothing to read from, as for a program started at boot.
		int Fd() const { return fd_; }
		// Over SSH or in a window, where the keyboard is that of another computer or not BB's to look for.
		bool Remote() const { return remote_; }
		// The keys pressed since the last call. Does not wait.
		std::vector<Key> Read();

	  private:
		int fd_ = -1;
		bool remote_ = false;
		termios before_{};
		KeyDecoder decoder_;
	};

	// Whether a keyboard is connected, from the text of /proc/bus/input/devices. Buttons and media keys do not count.
	bool HasKeyboard(const std::string &devices);
} // namespace bb::display
