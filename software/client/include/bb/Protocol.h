#pragma once
// The local socket between the agent and its clients (bb run, the display).
//
// A Unix domain socket: it exists only on the Jetson, and only the user who runs the agent (and root) can open it.
// One request is one line, `<source> <command line>`, where the source is `cli` or `keyboard`:
//
//   cli status
//   keyboard show "hello there"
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
	// Where a command came from. TASK is a step of a running task; the last three are for later input streams.
	enum class Source { CLI, KEYBOARD, TASK, NETWORK, VOICE, LLM };
	const char *Name(Source source);

	// How a command ended.
	struct Result {
		bool ok = true;
		std::string message; // one line, may be empty

		static Result Ok(std::string message = {}) { return {true, std::move(message)}; }
		static Result Error(std::string message) { return {false, std::move(message)}; }
	};

	inline constexpr std::size_t kMaxLine = 64 * 1024; // bytes in a request line

	// $BB_SOCKET, else /tmp/bb-<uid>/agent.sock. Not in /run/user, which is missing until the user logs in: an agent
	// started at boot and a later `bb run` have to agree on the path.
	std::string DefaultSocketPath();
} // namespace bb
