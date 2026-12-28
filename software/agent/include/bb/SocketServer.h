#pragma once
// The agent's side of the local socket (see Protocol.h).
#include <cstdint>
#include <map>
#include <string>

#include "bb/CommandRunner.h"

namespace bb {
	class SocketServer {
	  public:
		// Opens the socket, for this user only. Throws std::runtime_error, also when another agent has it.
		SocketServer(const std::string &path, CommandRunner &runner);
		~SocketServer();
		SocketServer(const SocketServer &) = delete;
		SocketServer &operator=(const SocketServer &) = delete;

		// Waits up to `timeout_ms` for something to do, then serves every client that has something.
		void Poll(int timeout_ms);

	  private:
		struct Connection {
			int fd = -1;
			std::string in, out;
			std::uint64_t command = 0;
			bool busy = false;   // a command is running; the next request waits
			bool closed = false; // drop it at the end of Poll
		};
		void Accept();
		void Read(Connection &c);
		void Serve(std::uint64_t id);
		void Write(Connection &c);
		void Send(std::uint64_t id, const std::string &line);
		void DropClosed();

		std::string path_;
		CommandRunner &runner_;
		int lock_ = -1;
		int listener_ = -1;
		std::map<std::uint64_t, Connection> connections_;
		std::uint64_t next_id_ = 1;
	};
} // namespace bb
