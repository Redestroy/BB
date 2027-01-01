#pragma once
// Programs that look at a photo, or at other data: they give back text, and if they want a picture.
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "bb/Camera.h"
#include "bb/Command.h"

namespace bb {
	class Agent;

	struct ToolSettings {
		std::vector<std::string> run; // {photo} or {data}, and {result}, in it stand for the two files
		double timeout = 30;          // s
		std::string help;
	};
	using Tools = std::map<std::string, ToolSettings>;
	// Takes one setting of a tool in a config file. Its `run` has to have {photo} or {data} in it: `data` says which. Throws
	// std::runtime_error.
	void SetTool(const Agent &agent, ToolSettings &tool, const std::string &data, const std::string &key,
	             const std::string &value);
	// Those in camera.conf. Throws std::runtime_error.
	Tools PhotoTools(const Agent &agent);
	// The same for a language model: "faces (finds faces)".
	std::vector<std::string> ToolNames(const Agent &agent);
	// The same for what `warn` can watch.
	std::vector<std::string> WarningNames(const Agent &agent);

	// What a tool gets, as a file with this ending, such as "jpg".
	struct ToolInput {
		std::string ending, data;
	};
	// Runs a tool in `folder` and prints its text. Then calls `done` with that text, and the picture that it made or null, and
	// ends with the result that this returns. The files are in memory, not on the SD card, and are gone after that. Throws
	// std::runtime_error.
	using ToolDone = std::function<Result(const std::string &text, PictureStore::Pointer made)>;
	std::unique_ptr<Job> RunTool(const std::string &name, const ToolSettings &tool, const std::string &folder,
	                             const ToolInput &input, ToolDone done);
	// Shows both on the display, for `done`.
	Result ShowFindings(Agent &agent, const std::string &caption, const std::string &text, const PictureStore::Pointer &made);
} // namespace bb
