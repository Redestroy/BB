#pragma once
// Questions about a picture, for the camera module.
#include <memory>
#include <string>

#include "bb/Command.h"

namespace bb {
	class Agent;

	struct Question {
		std::string text;
		std::string picture; // a JPEG file
		int width = 0, height = 0;
	};

	// Asks the model `model` from llm.conf. When that is empty, the picture goes only to models with `private = yes`, in your own
	// network. The job prints the answer and shows it on the display. Throws std::runtime_error.
	std::unique_ptr<Job> AskAboutPicture(Agent &agent, const std::string &model, const Question &question);
} // namespace bb
