#include "Connections.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace bb {
	bool IsLocalAddress(const std::string &ipv4) {
		in_addr address{};
		if (inet_pton(AF_INET, ipv4.c_str(), &address) != 1)
			return false;
		const std::uint32_t a = ntohl(address.s_addr);
		return a >> 24 == 10 || a >> 24 == 127 || a >> 20 == (172u << 4 | 1) || a >> 16 == (192u << 8 | 168) ||
		       a >> 16 == (169u << 8 | 254);
	}

	Connection::~Connection() {
		if (fd_ >= 0)
			close(fd_);
	}

	bool Connection::Closed() const {
		pollfd fd{fd_, POLLRDHUP, 0};
		return fd_ < 0 || (poll(&fd, 1, 0) > 0 && (fd.revents & (POLLRDHUP | POLLHUP | POLLERR | POLLNVAL)));
	}

	void Connection::ShutDown() const {
		if (fd_ >= 0)
			shutdown(fd_, SHUT_RDWR);
	}

	bool Connections::Open(int socket) {
		sockaddr_in peer{};
		socklen_t size = sizeof peer;
		char text[INET_ADDRSTRLEN];
		if (getpeername(socket, reinterpret_cast<sockaddr *>(&peer), &size) != 0 || peer.sin_family != AF_INET ||
		    !inet_ntop(AF_INET, &peer.sin_addr, text, sizeof text) || !IsLocalAddress(text))
			return false;
		const std::string address = text;
		const std::lock_guard<std::mutex> lock(mutex_);
		std::size_t same = 0;
		for (auto it = pending_.begin(); it != pending_.end();) {
			if (it->second.connection.Closed()) {
				it = pending_.erase(it);
				continue;
			}
			same += it->first.first == address;
			++it;
		}
		if (pending_.size() >= kMaxPending || same >= kMaxPerAddress)
			return false;
		const int copy = fcntl(socket, F_DUPFD_CLOEXEC, 0);
		if (copy < 0)
			return false;
		pending_[{address, ntohs(peer.sin_port)}] = Pending{Connection(copy), Clock::now()};
		return true;
	}

	Connection Connections::Take(const std::string &address, int port) {
		const std::lock_guard<std::mutex> lock(mutex_);
		const auto it = pending_.find({address, port});
		if (it == pending_.end())
			return Connection();
		Connection connection = std::move(it->second.connection);
		pending_.erase(it);
		return connection;
	}

	void Connections::Expire() {
		const std::lock_guard<std::mutex> lock(mutex_);
		const auto now = Clock::now();
		for (auto it = pending_.begin(); it != pending_.end();) {
			if (now - it->second.since < limit_) {
				++it;
				continue;
			}
			it->second.connection.ShutDown();
			it = pending_.erase(it);
		}
	}
} // namespace bb
