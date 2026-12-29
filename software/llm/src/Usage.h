#pragma once
// The log of requests to language models, and the limits on what they may cost.
//
// One file for each month, llm-usage-YYYY-MM.txt in $BB_STATE, else in ~/.local/state/bb. Each request is booked with the
// most it can cost before it is sent, and corrected after the answer. A request whose cost never became known, because
// the answer was late or BB lost power, so counts in full. A line is
//
//   <unix time> <backend> <model> start|end <tokens in> <tokens out> <cost in billionths of a dollar>
//
// The text of a request is never in it.
#include <cstdint>
#include <ctime>
#include <map>
#include <string>

namespace bb::llm {
	struct Price {
		double in = 0, out = 0; // dollars for a million tokens
		// In billionths of a dollar, rounded up.
		std::int64_t Cost(std::int64_t tokens_in, std::int64_t tokens_out) const;
	};
	struct Limits {
		double day = 0.25, month = 10; // dollars, for one backend
		int minute = 10;               // requests, for one backend
	};
	struct Amount {
		std::int64_t requests = 0, tokens_in = 0, tokens_out = 0, cost = 0;
	};
	struct Usage {
		Amount day, month;
		int minute = 0; // requests in the last 60 seconds
	};

	std::string UsageFolder();
	// By backend, for the day and month of `now` in local time. Empty when nothing is logged. Throws std::runtime_error.
	std::map<std::string, Usage> ReadUsage(const std::string &folder, std::time_t now);

	// One request in the log.
	class Booking {
	  public:
		// Books `most`. With `limits`, throws std::runtime_error instead when that would go over one of them.
		Booking(std::string folder, std::string backend, std::string model, std::int64_t most, const Limits *limits,
		        std::time_t now);
		// What it cost in the end.
		void Settle(std::int64_t tokens_in, std::int64_t tokens_out, std::int64_t cost);

	  private:
		std::string folder_, backend_, model_;
		std::int64_t booked_;
		std::time_t time_;
	};
} // namespace bb::llm
