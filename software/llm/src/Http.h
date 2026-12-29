#pragma once
// One HTTP request. A file of its own: compiled together with the JSON library, it takes too much of the Jetson's memory.
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace bb::llm {
	struct HttpRequest {
		std::string url;
		std::string json; // sent with POST, or empty for GET
		std::vector<std::pair<std::string, std::string>> headers;
		int connect_timeout = 2; // s
		int timeout = 30;        // s, for everything
	};
	struct HttpAnswer {
		int status = 0;
		std::string body;
	};

	// The request did not get to a model, so it cost nothing.
	struct NotSent : std::runtime_error {
		using std::runtime_error::runtime_error;
	};

	// Follows no redirects. Throws std::runtime_error with the reason when there is no whole answer.
	HttpAnswer Send(const HttpRequest &request);
} // namespace bb::llm
