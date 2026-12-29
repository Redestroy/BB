#pragma once
// A connection to the agent (see Protocol.h).
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "bb/Protocol.h"
#include "bb/Status.h"

namespace bb {
	// The agent cannot be reached, or the connection broke.
	class ConnectionError : public std::runtime_error {
	  public:
		using std::runtime_error::runtime_error;
	};

	class Client {
	  public:
		using OnLine = std::function<void(const std::string &line)>;

		// Connects. Throws ConnectionError.
		explicit Client(Source source, const std::string &socket_path = DefaultSocketPath());
		~Client();
		Client(const Client &) = delete;
		Client &operator=(const Client &) = delete;

		// Runs a command and waits until it ends.
		Result Run(const std::string &line, const OnLine &on_line);

		// The same without waiting, for a program with its own loop: Start a command, then call Poll until it returns
		// a result. Fd() becomes readable when there is something to Poll. One command at a time per Client.
		void Start(const std::string &line);
		void Start(const Request &request); // its source counts, not the one of the Client
		std::optional<Result> Poll(const OnLine &on_line);
		int Fd() const { return fd_; }

		// The agent's status record. It answers within milliseconds; polling a few times a second is fine.
		Status GetStatus();

	  private:
		std::optional<Result> TakeLines(const OnLine &on_line);
		bool Receive(bool wait);

		int fd_ = -1;
		Source source_;
		std::string buffer_;
	};
} // namespace bb
