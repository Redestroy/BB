#pragma once
// Asks one model for an answer in a fixed JSON form, over the OpenAI-style chat interface that Ollama, Gemini
// and OpenRouter have, or over Claude's own.
#include <cstdint>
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
		std::string problem; // why there is no usable text, or empty
		long tokens_in = 0, tokens_out = 0;
	};

	// Throws unless a server of your own answers and has the model.
	void CheckReachable(const BackendInfo &backend);
	// Throws NotSent (Http.h) when it cost nothing, else std::runtime_error with the reason.
	Answer Ask(const BackendInfo &backend, const Prompt &prompt);
	// More than the prompt can have.
	std::int64_t MostTokensIn(const Prompt &prompt);
} // namespace bb::llm
