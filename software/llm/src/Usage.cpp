#include "Usage.h"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <locale>
#include <pwd.h>
#include <sstream>
#include <stdexcept>
#include <sys/file.h>
#include <unistd.h>

namespace bb::llm {
	namespace {
		constexpr double kDollar = 1e9; // in the unit of the log

		std::tm Local(std::time_t time) {
			std::tm parts{};
			localtime_r(&time, &parts);
			return parts;
		}

		std::string FileName(const std::string &folder, std::time_t time) {
			const std::tm parts = Local(time);
			char name[64];
			std::strftime(name, sizeof name, "llm-usage-%Y-%m.txt", &parts);
			return folder + "/" + name;
		}

		// The open and locked log of a month. The lock ends with the object, or with the program.
		class Log {
		  public:
			Log(const std::string &folder, std::time_t time, bool write) : path_(FileName(folder, time)) {
				if (write) {
					std::error_code error;
					std::filesystem::create_directories(folder, error); // open() reports what is wrong
				}
				file_ = open(path_.c_str(), write ? O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC : O_RDONLY | O_CLOEXEC, 0600);
				if (file_ < 0 && !write && errno == ENOENT)
					return;
				if (file_ < 0)
					Fail();
				if (flock(file_, write ? LOCK_EX : LOCK_SH) != 0) {
					const int error = errno;
					close(file_);
					errno = error;
					Fail();
				}
			}
			~Log() {
				if (file_ >= 0)
					close(file_);
			}
			Log(const Log &) = delete;
			Log &operator=(const Log &) = delete;

			std::string Read() {
				std::string text;
				char data[4096];
				ssize_t n = 0;
				while (file_ >= 0 && (n = read(file_, data, sizeof data)) != 0) {
					if (n < 0 && errno != EINTR)
						Fail();
					if (n > 0)
						text.append(data, static_cast<std::size_t>(n));
				}
				return text;
			}
			// After a loss of power the last line can be half there; then this one starts below it.
			void Add(const std::string &line) {
				char last = '\n';
				const off_t size = lseek(file_, 0, SEEK_END);
				if (size > 0 && pread(file_, &last, 1, size - 1) != 1)
					Fail();
				const std::string text = (last == '\n' ? "" : "\n") + line + "\n";
				if (write(file_, text.data(), text.size()) != static_cast<ssize_t>(text.size()))
					Fail();
			}

		  private:
			[[noreturn]] void Fail() const {
				throw std::runtime_error("cannot use the usage log " + path_ + ": " + std::strerror(errno));
			}
			std::string path_;
			int file_ = -1;
		};

		std::map<std::string, Usage> Sum(const std::string &text, std::time_t now) {
			std::map<std::string, Usage> usage;
			const std::tm today = Local(now);
			std::istringstream lines(text);
			for (std::string line; std::getline(lines, line);) {
				std::istringstream words(line);
				words.imbue(std::locale::classic());
				std::int64_t time = 0;
				std::string backend, model, kind;
				Amount amount;
				if (!(words >> time >> backend >> model >> kind >> amount.tokens_in >> amount.tokens_out >> amount.cost) ||
				    (kind != "start" && kind != "end"))
					continue;
				amount.requests = kind == "start" ? 1 : 0;
				Usage &sum = usage[backend];
				const auto add = [&amount](Amount &to) {
					to.requests += amount.requests;
					to.tokens_in += amount.tokens_in;
					to.tokens_out += amount.tokens_out;
					to.cost += amount.cost;
				};
				add(sum.month);
				if (Local(static_cast<std::time_t>(time)).tm_mday == today.tm_mday)
					add(sum.day);
				if (time > now - 60 && time <= now)
					sum.minute += static_cast<int>(amount.requests);
			}
			return usage;
		}

		std::string Dollars(double amount) {
			std::ostringstream text;
			text.imbue(std::locale::classic());
			text << "$" << amount;
			return text.str();
		}

		// One word of a line.
		std::string Word(std::string text) {
			for (char &c : text)
				if (std::isspace(static_cast<unsigned char>(c)))
					c = '_';
			return text.empty() ? "-" : text;
		}
	} // namespace

	std::int64_t Price::Cost(std::int64_t tokens_in, std::int64_t tokens_out) const {
		// A dollar for a million tokens is a thousand billionths for each.
		return static_cast<std::int64_t>(std::ceil((tokens_in * in + tokens_out * out) * (kDollar / 1e6) - 1e-6));
	}

	std::string UsageFolder() {
		if (const char *folder = std::getenv("BB_STATE"); folder && *folder)
			return folder;
		const char *home = std::getenv("HOME");
		if (!home || !*home) {
			const passwd *user = getpwuid(getuid());
			home = user ? user->pw_dir : "";
		}
		return std::string(home) + "/.local/state/bb";
	}

	std::map<std::string, Usage> ReadUsage(const std::string &folder, std::time_t now) {
		return Sum(Log(folder, now, false).Read(), now);
	}

	Booking::Booking(std::string folder, std::string backend, std::string model, std::int64_t most, const Limits *limits,
	                 std::time_t now)
	    : folder_(std::move(folder)), backend_(Word(std::move(backend))), model_(Word(std::move(model))), booked_(most),
	      time_(now) {
		Log log(folder_, now, true); // locked from the check to the entry, for requests side by side
		if (limits) {
			const Usage usage = Sum(log.Read(), now)[backend_];
			if (usage.minute >= limits->minute)
				throw std::runtime_error("its limit of " + std::to_string(limits->minute) + " requests a minute is reached");
			if (static_cast<double>(usage.day.cost + most) > limits->day * kDollar)
				throw std::runtime_error("its limit of " + Dollars(limits->day) + " a day is reached");
			if (static_cast<double>(usage.month.cost + most) > limits->month * kDollar)
				throw std::runtime_error("its limit of " + Dollars(limits->month) + " a month is reached");
		}
		log.Add(std::to_string(time_) + " " + backend_ + " " + model_ + " start 0 0 " + std::to_string(most));
	}

	void Booking::Settle(std::int64_t tokens_in, std::int64_t tokens_out, std::int64_t cost) {
		// With the time of the start, so that both count for the same day.
		Log(folder_, time_, true)
		    .Add(std::to_string(time_) + " " + backend_ + " " + model_ + " end " + std::to_string(tokens_in) + " " +
		         std::to_string(tokens_out) + " " + std::to_string(cost - booked_));
	}
} // namespace bb::llm
