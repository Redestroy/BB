#include "bb/SocketServer.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace bb {
	namespace {
		constexpr std::size_t kMaxConnections = 16;
		constexpr std::size_t kMaxUnread = 4 * 1024 * 1024; // bytes a client may leave unread before it is dropped

		[[noreturn]] void Fail(const std::string &what) {
			throw std::runtime_error(what + ": " + std::strerror(errno));
		}

		// The socket's folder has to belong to this user and be closed to others: /tmp is open to everyone.
		void PrepareFolder(const std::string &path) {
			const std::size_t slash = path.rfind('/');
			if (slash == std::string::npos || slash == 0)
				return;
			const std::string folder = path.substr(0, slash);
			if (mkdir(folder.c_str(), 0700) != 0 && errno != EEXIST)
				Fail("cannot make " + folder);
			struct stat info;
			if (lstat(folder.c_str(), &info) != 0)
				Fail("cannot read " + folder);
			if (!S_ISDIR(info.st_mode) || info.st_uid != geteuid() || (info.st_mode & 022))
				throw std::runtime_error(folder + " has to be a folder that only this user can write to");
		}
	} // namespace

	SocketServer::SocketServer(const std::string &path, CommandRunner &runner) : path_(path), runner_(runner) {
		sockaddr_un address{};
		address.sun_family = AF_UNIX;
		if (path.size() >= sizeof address.sun_path)
			throw std::runtime_error("socket path is too long: " + path);
		std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
		PrepareFolder(path);
		try {
			const std::string lock_path = path + ".lock";
			lock_ = open(lock_path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
			if (lock_ < 0)
				Fail("cannot open " + lock_path);
			if (flock(lock_, LOCK_EX | LOCK_NB) != 0)
				throw std::runtime_error("another agent is running on " + path);
			// With the lock held, a socket file is a leftover. Anything else there is not ours to remove.
			struct stat info;
			if (lstat(path.c_str(), &info) == 0) {
				if (!S_ISSOCK(info.st_mode))
					throw std::runtime_error(path + " exists and is not a socket");
				unlink(path.c_str());
			}
			listener_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
			if (listener_ < 0)
				Fail("cannot open a socket");
			const mode_t mask = umask(0177);
			const int bound = bind(listener_, reinterpret_cast<const sockaddr *>(&address), sizeof address);
			umask(mask);
			if (bound != 0)
				Fail("cannot open " + path);
			if (listen(listener_, 8) != 0)
				Fail("cannot listen on " + path);
		} catch (...) {
			if (listener_ >= 0)
				close(listener_);
			if (lock_ >= 0)
				close(lock_);
			throw;
		}
	}

	SocketServer::~SocketServer() {
		for (auto &entry : connections_)
			entry.second.closed = true;
		DropClosed();
		unlink(path_.c_str());
		close(listener_);
		close(lock_);
	}

	void SocketServer::Poll(int timeout_ms) {
		std::vector<pollfd> fds;
		std::vector<std::uint64_t> ids;
		const bool room = connections_.size() < kMaxConnections;
		fds.push_back({room ? listener_ : -1, POLLIN, 0});
		for (const auto &[id, c] : connections_) {
			// A client that sends more than one request ahead has to wait.
			const short in = c.in.size() <= kMaxLine ? POLLIN : 0;
			fds.push_back({c.fd, static_cast<short>(in | (c.out.empty() ? 0 : POLLOUT)), 0});
			ids.push_back(id);
		}
		if (poll(fds.data(), fds.size(), timeout_ms) <= 0) {
			DropClosed();
			return;
		}
		for (std::size_t i = 0; i < ids.size(); ++i) {
			Connection &c = connections_.at(ids[i]);
			const short events = fds[i + 1].revents;
			if (events & (POLLERR | POLLNVAL))
				c.closed = true;
			if (events & (POLLIN | POLLHUP))
				Read(c);
			if (events & POLLHUP)
				c.closed = true;
			Serve(ids[i]);
			if (!c.out.empty())
				Write(c);
		}
		if (fds[0].revents & POLLIN)
			Accept();
		DropClosed();
	}

	void SocketServer::Accept() {
		const int fd = accept4(listener_, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
		if (fd >= 0)
			connections_[next_id_++].fd = fd;
	}

	void SocketServer::Read(Connection &c) {
		char data[4096];
		while (!c.closed && c.in.size() <= kMaxLine) {
			const ssize_t n = recv(c.fd, data, sizeof data, 0);
			if (n > 0)
				c.in.append(data, static_cast<std::size_t>(n));
			else if (n < 0 && errno == EINTR)
				continue;
			else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
				return;
			else
				c.closed = true;
		}
	}

	void SocketServer::Serve(std::uint64_t id) {
		Connection &c = connections_.at(id);
		while (!c.busy && !c.closed) {
			const std::size_t end = c.in.find('\n');
			if (end == std::string::npos || end > kMaxLine) {
				if (c.in.size() > kMaxLine) {
					Send(id, "error the command is too long");
					Write(c);
					c.closed = true;
				}
				return;
			}
			const std::string request = c.in.substr(0, end);
			c.in.erase(0, end + 1);
			const std::size_t space = request.find(' ');
			const std::string source = request.substr(0, space);
			const std::string line = space == std::string::npos ? "" : request.substr(space + 1);
			// Only what local people type may come in here. Later sources get their own way in, with its own login.
			if (source != Name(Source::CLI) && source != Name(Source::KEYBOARD)) {
				Send(id, "error a request starts with 'cli' or 'keyboard'");
				continue;
			}
			c.busy = true;
			c.command = runner_.Run(
			    line, source == Name(Source::CLI) ? Source::CLI : Source::KEYBOARD,
			    [this, id](const std::string &text) { Send(id, "| " + text); },
			    [this, id](const Result &result) {
				    Send(id, std::string(result.ok ? "ok" : "error") + (result.message.empty() ? "" : " " + result.message));
				    const auto it = connections_.find(id);
				    if (it != connections_.end())
					    it->second.busy = false;
			    });
		}
	}

	void SocketServer::Send(std::uint64_t id, const std::string &line) {
		const auto it = connections_.find(id);
		if (it == connections_.end() || it->second.closed)
			return;
		it->second.out += line;
		it->second.out += '\n';
		if (it->second.out.size() > kMaxUnread)
			it->second.closed = true;
	}

	void SocketServer::Write(Connection &c) {
		std::size_t sent = 0;
		while (sent < c.out.size()) {
			const ssize_t n = send(c.fd, c.out.data() + sent, c.out.size() - sent, MSG_NOSIGNAL);
			if (n >= 0)
				sent += static_cast<std::size_t>(n);
			else if (errno == EINTR)
				continue;
			else {
				if (errno != EAGAIN && errno != EWOULDBLOCK)
					c.closed = true;
				break;
			}
		}
		c.out.erase(0, sent);
	}

	void SocketServer::DropClosed() {
		for (auto it = connections_.begin(); it != connections_.end();) {
			if (!it->second.closed) {
				++it;
				continue;
			}
			const Connection c = std::move(it->second);
			it = connections_.erase(it);
			close(c.fd);
			if (c.busy)
				runner_.Cancel(c.command);
		}
	}
} // namespace bb
