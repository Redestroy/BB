#pragma once
// Turns MRS task text into tasks. It knows nothing about running them: a TaskSet is all that a source of tasks and the
// TaskRunner share. Another source, such as the network, makes a TaskSet and hands it to the same runner.
#include <memory>
#include <string>
#include <vector>

#include <mrs/task/Function.h>
#include <mrs/task/Task.h>

namespace bb {
	struct TaskSet {
		std::string name; // for people: where the tasks came from
		std::vector<std::unique_ptr<MRS::Task::Task>> tasks;
	};

	class TaskCommands;

	// Must outlive the tasks it made. Both functions throw std::runtime_error with a message for the user.
	class TaskReader {
	  public:
		// `commands` gets the BB commands in the tasks.
		explicit TaskReader(TaskCommands &commands) : commands_(commands) {}

		// `network`: see Request in Protocol.h.
		TaskSet FromText(const std::string &text, const std::string &name, bool network = false) const;
		TaskSet FromFile(const std::string &path, bool network = false) const;

	  private:
		TaskCommands &commands_;
		MRS::Task::FunctionRegistry functions_; // tasks refer to it
	};
} // namespace bb
