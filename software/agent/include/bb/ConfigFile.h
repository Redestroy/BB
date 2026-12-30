#pragma once
// Reads the .conf files of the agent: [section] lines, NAME = VALUE lines, and comment lines that start with '#'.
#include <functional>
#include <string>

namespace bb {
	class Agent;

	// Takes one setting of a section. Throws std::runtime_error for one it does not know.
	using SetValue = std::function<void(const std::string &key, const std::string &value)>;

	// "~/x" as a path in the home folder of the agent's user; any other path as it is.
	std::string HomePath(const std::string &path);
	// Whether an http:// address is on this machine, so that a key sent there stays on it.
	bool StaysLocal(const std::string &url);

	// Calls `open` with the text of each [section] line, and what it returns with each setting that follows. The path is
	// as for Agent::Path. Throws std::runtime_error, with the file and line of a mistake.
	void ReadConfigFile(const Agent &agent, const std::string &file,
	                    const std::function<SetValue(const std::string &header)> &open);
} // namespace bb
