#pragma once
// One HTTP request. A file of its own: compiled together with the JSON library, it takes too much of the Jetson's memory.
#include <string>

namespace bb::llm {
	struct HttpRequest {
		std::string url;
		std::string json;        // sent with POST, or empty for GET
		int connect_timeout = 2; // s
		int timeout = 30;        // s, for everything
	};
	struct HttpAnswer {
		int status = 0;
		std::string body;
	};

	// Follows no redirects. Throws std::runtime_error with the reason when there is no whole answer.
	HttpAnswer Send(const HttpRequest &request);
} // namespace bb::llm
