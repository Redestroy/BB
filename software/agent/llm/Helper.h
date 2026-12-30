#pragma once
// Asking bb-llm, the program that talks to language models and speech services. llm/src/Request.h has the format.
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "LlmConfig.h"
#include "bb/Command.h"

namespace bb {
	using Route = std::vector<std::string>; // names of backends, in the order they are tried
	using Backends = std::map<std::string, LlmBackend>;

	// One field of a request line.
	std::string Field(const std::string &text);
	// The lines about the backends of a route, and the limits. They end the request for a text.
	std::string BackendLines(const Backends &backends, const Route &route, const llm::Limits &limits);
	// Starts bb-llm.
	std::unique_ptr<Job> StartHelper(const Backends &backends, const Route &route, const std::string &request);

	// What bb-llm says, for every kind of request.
	struct Reply {
		std::string kind, used, failed, other;
		std::vector<std::string> lines; // commands, an answer in words, or the text of speech

		void Take(const std::string &line);
		// Why there is none. `who` is what was asked, such as "language model".
		Result Problem(const Result &ended, const std::string &who) const;
	};
} // namespace bb
