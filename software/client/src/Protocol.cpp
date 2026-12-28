#include "bb/Protocol.h"

#include <cstdlib>
#include <unistd.h>

namespace bb {
	const char *Name(Source source) {
		switch (source) {
		case Source::CLI:
			return "cli";
		case Source::KEYBOARD:
			return "keyboard";
		case Source::TASK:
			return "task";
		case Source::NETWORK:
			return "network";
		case Source::VOICE:
			return "voice";
		case Source::LLM:
			return "llm";
		}
		return "unknown";
	}

	std::string DefaultSocketPath() {
		if (const char *path = std::getenv("BB_SOCKET"); path && *path)
			return path;
		return "/tmp/bb-" + std::to_string(getuid()) + "/agent.sock";
	}
} // namespace bb
