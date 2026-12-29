#include "bb/Protocol.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <unistd.h>

#include "bb/Text.h"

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

	std::string WriteRequest(const Request &request) {
		std::string line = std::string(Name(request.source)) + " ";
		if (request.source == Source::NETWORK)
			line += (request.read_only ? "watch " : "control ") + std::to_string(request.text.size()) + " ";
		else if (!request.text.empty() || request.read_only)
			throw std::invalid_argument("only a request from the network has a text or a level");
		line += CleanLine(request.line);
		if (line.size() >= kMaxLine)
			throw std::invalid_argument("the command is too long");
		if (request.text.size() > kMaxText)
			throw std::invalid_argument("the text is too long");
		return line + "\n" + request.text;
	}

	Request ReadRequest(const std::string &line, std::size_t &text_size) {
		std::size_t at = 0;
		const auto word = [&] {
			const std::size_t end = std::min(line.find(' ', at), line.size());
			const std::string found = line.substr(at, end - at);
			at = std::min(end + 1, line.size());
			return found;
		};
		Request request;
		text_size = 0;
		const std::string source = word();
		if (source == Name(Source::KEYBOARD))
			request.source = Source::KEYBOARD;
		else if (source == Name(Source::NETWORK)) {
			request.source = Source::NETWORK;
			request.network = true;
			const std::string level = word(), size = word();
			const bool number = !size.empty() && size.size() <= 7 &&
			                    std::all_of(size.begin(), size.end(), [](unsigned char c) { return std::isdigit(c); });
			if ((level != "watch" && level != "control") || !number || std::stoul(size) > kMaxText)
				throw std::invalid_argument("a request from the network needs a level and a size");
			request.read_only = level == "watch";
			text_size = std::stoul(size);
		} else if (source != Name(Source::CLI))
			throw std::invalid_argument("a request starts with 'cli', 'keyboard' or 'network'");
		request.line = line.substr(at);
		return request;
	}

	std::string DefaultSocketPath() {
		if (const char *path = std::getenv("BB_SOCKET"); path && *path)
			return path;
		return "/tmp/bb-" + std::to_string(getuid()) + "/agent.sock";
	}
} // namespace bb
