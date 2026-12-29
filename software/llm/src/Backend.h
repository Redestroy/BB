#pragma once
// Asks one model for an answer in a fixed JSON form, over the OpenAI-style chat interface that Ollama has.
#include <string>

#include "Request.h"

namespace bb::llm {
	struct Prompt {
		std::string system, text;
		std::string schema; // the JSON schema of the answer
		int max_tokens = 1000;
	};
	struct Answer {
		std::string text;
		long tokens_in = 0, tokens_out = 0;
	};

	// Throws std::runtime_error with the reason when there is no whole answer.
	Answer Ask(const BackendInfo &backend, const Prompt &prompt);
} // namespace bb::llm
