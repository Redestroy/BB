#pragma once
// The local socket between the agent and its clients (bb run, the display).
//
// A Unix domain socket: it exists only on the Jetson, and only the user who runs the agent (and root) can open it.
// One request is one line, `<source> <command line>`, where the source is `cli` or `keyboard`:
//
//   cli status
//   keyboard show "hello there"
//
// bb-network passes on what came over the network with two more fields, `network <level> <bytes> <command line>`. The
// level is `watch` (only commands that read) or `control`, and that many bytes of text follow the line:
//
//   network control 0 show hello
//
// The answer is any number of output lines, each after "| ", then one last line, `ok` or `error`, with an optional
// message:
//
//   | idle, up 12 s
//   ok
//
// A connection carries one request after another. Closing it cancels the request that is running; for commands that
// run side by side, open more connections.
#include <cstddef>
#include <string>
#include <utility>

namespace bb {
	// Where a command came from. TASK is a step of a running task; the last two are for later input streams.
	enum class Source { CLI, KEYBOARD, TASK, NETWORK, VOICE, LLM };
	const char *Name(Source source);

	// How a command ended.
	struct Result {
		bool ok = true;
		std::string message; // one line, may be empty

		static Result Ok(std::string message = {}) { return {true, std::move(message)}; }
		static Result Error(std::string message) { return {false, std::move(message)}; }
	};

	inline constexpr std::size_t kMaxLine = 64 * 1024;   // bytes in a request line
	inline constexpr std::size_t kMaxText = 1024 * 1024; // bytes of tasks, in a request or a file

	struct Request {
		std::string line; // the command line
		Source source = Source::CLI;
		std::string text;       // for `task add` and `task load`: the tasks, in place of an argument
		bool read_only = false; // only commands that read state (Command::query)
		// It came over the network, also as a step of a task that did. Such a command opens only files in the config and
		// assets folders.
		bool network = false;
	};
	// The answer when a read_only request asks for more.
	inline constexpr const char *kReadOnly = "this key may only watch";

	// The request as it goes over the socket. Throws std::invalid_argument when it is too long.
	std::string WriteRequest(const Request &request);
	// The first line of a request, without its line break. `text_size` is how much text follows. Throws
	// std::invalid_argument when it is not a request.
	Request ReadRequest(const std::string &line, std::size_t &text_size);

	// $BB_SOCKET, else /tmp/bb-<uid>/agent.sock. Not in /run/user, which is missing until the user logs in: an agent
	// started at boot and a later `bb run` have to agree on the path.
	std::string DefaultSocketPath();
} // namespace bb
