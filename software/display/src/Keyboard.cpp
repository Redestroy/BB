#include "Keyboard.h"

#include <cstdlib>
#include <map>
#include <poll.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace bb::display {
	std::vector<Key> KeyDecoder::Feed(std::string_view bytes) {
		using Kind = Key::Kind;
		static const std::map<std::string, Kind> sequences = {
		    {"[A", Kind::UP},     {"[B", Kind::DOWN},     {"[C", Kind::RIGHT},    {"[D", Kind::LEFT},       {"OA", Kind::UP},
		    {"OB", Kind::DOWN},   {"OC", Kind::RIGHT},    {"OD", Kind::LEFT},     {"[H", Kind::HOME},       {"[F", Kind::END},
		    {"OH", Kind::HOME},   {"OF", Kind::END},      {"[1~", Kind::HOME},    {"[7~", Kind::HOME},      {"[4~", Kind::END},
		    {"[8~", Kind::END},   {"[3~", Kind::DELETE},  {"[5~", Kind::PAGE_UP}, {"[6~", Kind::PAGE_DOWN}, {"[[A", Kind::LISTEN},
		    {"OP", Kind::LISTEN}, {"[11~", Kind::LISTEN},
		};
		waiting_ += bytes;
		std::vector<Key> keys;
		std::size_t at = 0;
		while (at < waiting_.size()) {
			const auto c = static_cast<unsigned char>(waiting_[at]);
			if (c == 0x1B) {
				// A sequence: ESC, then [ or O, then up to a letter or ~. F1 on the console is ESC [ [ A.
				if (at + 1 == waiting_.size() || (waiting_[at + 1] != '[' && waiting_[at + 1] != 'O')) {
					keys.push_back({Kind::ESCAPE, {}});
					++at;
					continue;
				}
				std::size_t end = at + 2;
				if (end < waiting_.size() && waiting_[end] == '[')
					++end;
				while (end < waiting_.size() && (waiting_[end] < '@' || waiting_[end] > '~'))
					++end;
				if (end >= waiting_.size())
					break; // the rest is still to come
				if (const auto found = sequences.find(waiting_.substr(at + 1, end - at)); found != sequences.end())
					keys.push_back({found->second, {}});
				at = end + 1;
			} else if (c == '\r' || c == '\n') {
				keys.push_back({Kind::ENTER, {}});
				++at;
			} else if (c == 0x7F || c == 0x08) {
				keys.push_back({Kind::BACKSPACE, {}});
				++at;
			} else if (c == 0x03 || c == 0x11) {
				keys.push_back({c == 0x03 ? Kind::CANCEL : Kind::QUIT, {}});
				++at;
			} else if (c < 0x20) {
				++at; // no use for other control characters
			} else {
				const std::size_t size = c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
				if (at + size > waiting_.size())
					break;
				keys.push_back({Kind::TEXT, waiting_.substr(at, size)});
				at += size;
			}
		}
		waiting_.erase(0, at);
		return keys;
	}

	Terminal::Terminal() {
		struct stat info;
		if (!isatty(STDIN_FILENO) || tcgetattr(STDIN_FILENO, &before_) != 0 || fstat(STDIN_FILENO, &info) != 0)
			return;
		fd_ = STDIN_FILENO;
		remote_ = major(info.st_rdev) != 4;
		termios raw = before_;
		raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO | ISIG | IEXTEN);
		raw.c_iflag &= ~static_cast<tcflag_t>(IXON | ICRNL);
		raw.c_cc[VMIN] = 1;
		raw.c_cc[VTIME] = 0;
		tcsetattr(fd_, TCSAFLUSH, &raw);
	}

	Terminal::~Terminal() {
		if (isatty(STDIN_FILENO))
			tcsetattr(STDIN_FILENO, TCSAFLUSH, &before_);
	}

	std::vector<Key> Terminal::Read() {
		std::vector<Key> keys;
		pollfd ready{fd_, POLLIN, 0};
		while (fd_ >= 0 && poll(&ready, 1, 0) > 0) {
			char data[256];
			const ssize_t n = read(fd_, data, sizeof data);
			if (n <= 0) {
				fd_ = -1; // the terminal is gone
				break;
			}
			for (Key &key : decoder_.Feed({data, static_cast<std::size_t>(n)}))
				keys.push_back(std::move(key));
		}
		return keys;
	}

	bool HasKeyboard(const std::string &devices) {
		std::istringstream lines(devices);
		bool handler = false;
		for (std::string line; std::getline(lines, line);) {
			if (line.empty())
				handler = false;
			else if (line.compare(0, 12, "H: Handlers=") == 0)
				handler = (" " + line.substr(12) + " ").find(" kbd ") != std::string::npos;
			else if (line.compare(0, 6, "B: EV=") == 0 && handler) {
				// It repeats keys and has lights; the Jetson's buttons and a keyboard's media keys do not have both.
				const unsigned long kinds = std::strtoul(line.c_str() + 6, nullptr, 16);
				if ((kinds >> 0x11 & 1) && (kinds >> 0x14 & 1))
					return true;
			}
		}
		return false;
	}
} // namespace bb::display
