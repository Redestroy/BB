#pragma once
// llm.conf, and llm.local.conf over it: the models, and what they may do. config/README.md has the format.
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Usage.h"

namespace bb {
	class Agent;

	struct LlmBackend {
		bool claude = false; // Claude's own interface, else the OpenAI-style one
		std::string url, model;
		std::string effort;      // how much the model thinks first, or empty to leave it to the model
		int timeout = 30;        // s
		bool is_private = false; // in your own network, so it may learn the names of devices
		std::string key_file;    // see KeyFile.h, or empty
		std::optional<llm::Price> price;
	};

	// When a question is complex. Each sign that it has gives a point, a very long one gives two.
	struct Complexity {
		int points = 2;                       // that make it complex
		int longer = 400, much_longer = 1500; // characters
		int sentences = 3;
		std::vector<std::string> words;  // or phrases, in lower case
		std::vector<std::string> always; // the same, but each is enough by itself
		int Score(const std::string &text) const;
	};

	struct LlmConfig {
		enum class Level { RUN, ASK };
		std::map<std::string, LlmBackend> backends;
		llm::Limits limits; // for each backend with a price
		// The backends for each kind of request, in the order they are tried: `command` for `do`, `question` for `ask`, and
		// `complex` for a question that scores as such.
		std::map<std::string, std::vector<std::string>> routes;
		Complexity complexity;
		std::map<std::string, Level> commands; // what a model may choose; any other command it may not
	};

	// For the settings of a speech service too (software/voice). They throw std::runtime_error with what is wrong.
	std::vector<std::string> ReadList(const std::string &value); // "a, b c" as {"a", "b c"}
	void SetBackend(LlmBackend &backend, const std::string &key, const std::string &value);
	void CheckBackend(const LlmBackend &backend, const std::string &where);

	// Read again for every request. Throws std::runtime_error, with the file and line of a mistake.
	LlmConfig ReadLlmConfig(Agent &agent);
} // namespace bb
