#pragma once
// Watches connections from the moment they open until their request has arrived. The web server gives each connection a
// thread and only limits how long it is silent, so slow or idle strangers could otherwise use up all threads.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace bb {
	// True for this computer and for addresses that are only used inside a home or office network.
	bool IsLocalAddress(const std::string &ipv4);

	// A second handle on a connection, to see whether the other side is still there.
	class Connection {
	  public:
		explicit Connection(int fd = -1) : fd_(fd) {}
		~Connection();
		Connection(Connection &&other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
		Connection &operator=(Connection &&other) noexcept {
			std::swap(fd_, other.fd_);
			return *this;
		}
		// The other side has closed the connection.
		bool Closed() const;
		void ShutDown() const;

	  private:
		int fd_;
	};

	class Connections {
	  public:
		using Clock = std::chrono::steady_clock;
		static constexpr std::size_t kMaxPending = 12;   // fewer than the server has threads
		static constexpr std::size_t kMaxPerAddress = 8; // of these

		explicit Connections(std::chrono::milliseconds limit = std::chrono::seconds(20)) : limit_(limit) {}

		// For a new connection. False when it is to be closed: it is not from the local network, or too many are waiting.
		bool Open(int socket);
		// The request has arrived, or was refused: takes the connection off the list.
		Connection Take(const std::string &address, int port);
		// Closes those whose request took too long. Call it about once a second.
		void Expire();

	  private:
		struct Pending {
			Connection connection;
			Clock::time_point since;
		};
		const std::chrono::milliseconds limit_;
		std::mutex mutex_;
		std::map<std::pair<std::string, int>, Pending> pending_;
	};
} // namespace bb
