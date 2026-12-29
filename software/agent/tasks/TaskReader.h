#pragma once
// Turns MRS text into tasks and behaviours. It knows nothing about running them: a TaskSet is all that a source of tasks and the
// TaskRunner share. Another source, such as the network, makes a TaskSet and hands it to the same runner.
#include <memory>
#include <string>
#include <vector>

#include <mrs/task/BehaviourLibrary.h>
#include <mrs/task/Function.h>
#include <mrs/task/Task.h>

namespace bb {
	struct TaskSet {
		std::string name; // for people: where the tasks came from
		std::vector<std::unique_ptr<MRS::Task::Task>> tasks;
	};

	class TaskCommands;

	// Every function that reads throws std::runtime_error with a message for the user.
	class TaskReader {
	  public:
		// `commands` gets the BB commands in the tasks. `functions` must outlive the tasks and behaviours.
		TaskReader(TaskCommands &commands, const MRS::Task::FunctionRegistry &functions)
		    : commands_(commands), functions_(functions) {}

		// `network`: see Request in Protocol.h.
		TaskSet FromText(const std::string &text, const std::string &name, bool network = false) const;
		TaskSet FromFile(const std::string &path, bool network = false) const;
		// The entries of a behaviour library, a .mrsb file (MRS spec 03 §7).
		std::vector<MRS::Task::BehaviourEntry> BehavioursFromFile(const std::string &path, bool network = false) const;

	  private:
		TaskCommands &commands_;
		const MRS::Task::FunctionRegistry &functions_;
	};
} // namespace bb
