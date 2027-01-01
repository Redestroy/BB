#pragma once
// The BB agent: one background process that takes commands, runs tasks on the MRS head node and keeps the status.
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "bb/Command.h"
#include "bb/CommandRunner.h"
#include "bb/HeadNode.h"
#include "bb/Module.h"
#include "bb/Picture.h"
#include "bb/Status.h"
#include "bb/TaskCommands.h"

namespace bb {
	// A part of a condition that BB watches, such as `camera.light < 10` for `warn dark`.
	struct FieldWatch {
		std::string field;
		std::string condition; // what follows the field, such as "< 10"; empty for a field that has to be yes, or "no"
		std::optional<double> limit;
		std::string name; // of the warning
	};

	class Agent {
	  public:
		// Sets up and starts the modules on the device tree in <config_dir>/bb.mrsd. Throws when any of it fails.
		Agent(std::string config_dir, std::vector<std::unique_ptr<Module>> modules);
		~Agent();
		Agent(const Agent &) = delete;
		Agent &operator=(const Agent &) = delete;

		CommandRegistry &Commands() { return commands_; }
		CommandRunner &Runner() { return runner_; }
		HeadNode &Head() { return head_; }
		// For whoever makes tasks from text: the commands in them.
		TaskCommands &StepCommands() { return task_commands_; }
		// The live status record. Status.h says which module writes what.
		Status &State() { return status_; }

		// What `warn` watches now, for whoever shows the fields. The camera module writes it.
		std::vector<FieldWatch> &Watched() { return watched_; }

		// Shows a picture on the display, in place of the last one. False when it is too large for that.
		bool Show(ShownPicture picture);
		// The last one. Null when there was none.
		const ShownPicture *Shown() const { return shown_ ? &*shown_ : nullptr; }

		// A path given to a command or in a config file. Relative ones start at the config folder, because the agent
		// does not know the folder a command was typed in; those with "assets/" or "photos/" in front, at the
		// folder for those. With `network` (Call::network) it has to be in one of the three, or this throws std::runtime_error.
		std::string Path(const std::string &path, bool network = false) const;
		// Whether a file is in the assets folder, and so came from a device: what it holds may do no more than a request.
		bool IsAsset(const std::string &full_path) const;
		// The whole file. Throws std::runtime_error.
		std::string ReadFile(const std::string &path) const;

		// One round of work: the robot controller, the running commands, then the modules.
		void Tick();

		// Where `photo` puts its pictures. It may not exist yet.
		const std::string &PhotosFolder() const { return photos_dir_; }

	  private:
		std::string config_dir_, assets_dir_, photos_dir_;
		Status status_;
		std::vector<FieldWatch> watched_;
		std::optional<ShownPicture> shown_;
		CommandRegistry commands_;
		HeadNode head_;
		std::vector<std::unique_ptr<Module>> modules_;
		CommandRunner runner_; // after modules_, so that jobs end before the module that made them
		TaskCommands task_commands_;
	};
} // namespace bb
