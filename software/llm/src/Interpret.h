#pragma once
// Turns text into BB commands, answers a question, or turns speech into text, with the first backend that gives a usable answer.
#include <iosfwd>

#include "Backend.h"

namespace bb::llm {
	inline constexpr std::size_t kMaxCommands = 5;

	// For a question, which is a request without commands.
	Prompt MakeQuestion(const Request &request);
	// What the model is told, with the private names only when `with_private` is set.
	Prompt MakePrompt(const Request &request, bool with_private);
	// The same as JSON, for trying it out on a model.
	std::string ShowPrompt(const Request &request);
	// The answer as lines `kind ...` and `run ...`. Throws std::runtime_error when it is not one that was asked for.
	std::string ReadAnswer(const Request &request, const std::string &json);
	// Writes the lines of Request.h. False when no backend gave an answer.
	bool Interpret(const Request &request, std::ostream &out);
} // namespace bb::llm
