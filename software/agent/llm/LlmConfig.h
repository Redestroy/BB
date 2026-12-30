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

	struct LlmConfig {
		enum class Level { RUN, ASK };
		std::map<std::string, LlmBackend> backends;
		llm::Limits limits;                     // for each backend with a price
		std::vector<std::string> command_route; // the backends for `do`, in the order they are tried
		std::map<std::string, Level> commands;  // what a model may choose; any other command it may not
	};

	// Read again for every request. Throws std::runtime_error, with the file and line of a mistake.
	LlmConfig ReadLlmConfig(Agent &agent);
} // namespace bb
