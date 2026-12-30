#pragma once
// Programs that look at a photo: they give back text, and if they want a changed photo.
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
		std::vector<std::string> run; // {photo} and {result} in it stand for the two files
		double timeout = 30;          // s
		std::string help;
	};
	using Tools = std::map<std::string, ToolSettings>;
	// Those in camera.conf, for a language model: "faces (finds faces)". Throws std::runtime_error.
	std::vector<std::string> ToolNames(const Agent &agent);
	// The same for what `warn` can watch.
	std::vector<std::string> WarningNames(const Agent &agent);

	// Runs a tool in `folder` on the photo and prints its text. Then calls `done` with that text, and the changed photo or null,
	// and ends with the result that this returns. The files are in memory, not on the SD card, and are gone after that. Throws
	// std::runtime_error.
	using ToolDone = std::function<Result(const std::string &text, PictureStore::Pointer changed)>;
	std::unique_ptr<Job> RunTool(const std::string &name, const ToolSettings &tool, const std::string &folder,
	                             const std::string &photo, ToolDone done);
} // namespace bb
