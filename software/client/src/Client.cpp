#include "bb/Client.h"

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "bb/Text.h"

namespace bb {
	Client::Client(Source source, const std::string &path) : source_(source) {
		sockaddr_un address{};
		address.sun_family = AF_UNIX;
		if (path.size() >= sizeof address.sun_path)
			throw ConnectionError("socket path is too long: " + path);
		std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
		fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
		if (fd_ < 0)
			throw ConnectionError(std::string("cannot open a socket: ") + std::strerror(errno));
		if (connect(fd_, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0) {
			const int error = errno;
			close(fd_);
			throw ConnectionError("cannot reach the agent at " + path + ": " + std::strerror(error));
		}
		// /tmp is open to every user: do not talk to an agent someone else started there.
		ucred peer{};
		socklen_t size = sizeof peer;
		const bool known = getsockopt(fd_, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0;
		if (getuid() != 0 && (!known || (peer.uid != getuid() && peer.uid != 0))) {
			close(fd_);
			throw ConnectionError("the agent at " + path + " belongs to another user");
		}
	}

	Client::~Client() {
		close(fd_);
	}

	void Client::Start(const std::string &line) {
		const std::string request = std::string(Name(source_)) + " " + CleanLine(line) + "\n";
		if (request.size() > kMaxLine)
			throw std::invalid_argument("the command is too long");
		for (std::size_t sent = 0; sent < request.size();) {
			const ssize_t n = send(fd_, request.data() + sent, request.size() - sent, MSG_NOSIGNAL);
			if (n < 0 && errno == EINTR)
				continue;
			if (n < 0)
				throw ConnectionError(std::string("lost the agent: ") + std::strerror(errno));
			sent += static_cast<std::size_t>(n);
		}
	}

	std::optional<Result> Client::Poll(const OnLine &on_line) {
		while (true) {
			if (auto result = TakeLines(on_line))
				return result;
			if (!Receive(false))
				return std::nullopt;
		}
	}

	Result Client::Run(const std::string &line, const OnLine &on_line) {
		Start(line);
		while (true) {
			if (auto result = TakeLines(on_line))
				return *result;
			Receive(true);
		}
	}

	Status Client::GetStatus() {
		std::vector<std::string> lines;
		const Result result = Run("status raw", [&](const std::string &line) { lines.push_back(line); });
		if (!result.ok)
			throw ConnectionError("no status: " + result.message);
		return ReadStatus(lines);
	}

	bool Client::Receive(bool wait) {
		char data[4096];
		while (true) {
			const ssize_t n = recv(fd_, data, sizeof data, wait ? 0 : MSG_DONTWAIT);
			if (n > 0) {
				buffer_.append(data, static_cast<std::size_t>(n));
				return true;
			}
			if (n == 0)
				throw ConnectionError("the agent closed the connection");
			if (errno == EINTR)
				continue;
			if (!wait && (errno == EAGAIN || errno == EWOULDBLOCK))
				return false;
			throw ConnectionError(std::string("lost the agent: ") + std::strerror(errno));
		}
	}

	std::optional<Result> Client::TakeLines(const OnLine &on_line) {
		std::size_t start = 0, end;
		std::optional<Result> result;
		while (!result && (end = buffer_.find('\n', start)) != std::string::npos) {
			const std::string line = buffer_.substr(start, end - start);
			start = end + 1;
			const auto rest = [&](std::size_t n) { return line.size() > n ? line.substr(n + 1) : std::string(); };
			if (line.compare(0, 2, "| ") == 0) {
				if (on_line)
					on_line(line.substr(2));
			} else if (line == "ok" || line.compare(0, 3, "ok ") == 0) {
				result = Result::Ok(rest(2));
			} else if (line == "error" || line.compare(0, 6, "error ") == 0) {
				result = Result::Error(rest(5));
			} else {
				throw ConnectionError("the agent sent a line that is not part of the protocol");
			}
		}
		buffer_.erase(0, start);
		return result;
	}
} // namespace bb
