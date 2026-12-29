#pragma once
// BB commands as steps of MRS tasks: the action A_RUN, which cmake/Mrs.cmake adds to MRS.
//
//   A_1: A_RUN "show hello"/
//
// An MRS action carries one number and no text. So the reader of a task gives the text to Add and puts the number it
// gets in the action. A node of the device tree, type commands.bb, takes the action as any MRS actuator does: it runs
// the command as Source::TASK, reports RUNNING until the command ends, then DONE or FAILED. Which commands a task may use is
// Command::in_tasks.
//
// While a task is paused its command goes on, and the task gets the result when it resumes. When the task ends in any
// other way, the command is cancelled.
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "bb/CommandRunner.h"
#include "bb/HeadNode.h"
#include "bb/Status.h"

namespace bb {
	inline constexpr const char *kRunAction = "A_RUN";

	class TaskCommands {
	  public:
		// Registers the node type. Reports into status.task_output.
		TaskCommands(const CommandRegistry &commands, CommandRunner &runner, HeadNode &head, Status &status);
		TaskCommands(const TaskCommands &) = delete;
		TaskCommands &operator=(const TaskCommands &) = delete;

		// The number that stands for this command line in an action. Throws std::runtime_error, with a message for the
		// user, when it is not a command that tasks may use.
		// `network`: see Request in Protocol.h.
		std::int64_t Add(const std::string &line, bool network = false);
		// The command line of a number, or null.
		const std::string *Find(std::int64_t number) const;

		// Why the command of the task that fails in this tick failed; else empty. For a task listener.
		const std::string &Error() const { return error_; }
		// The same, but kept until a task starts another command: a task fails a tick after the behaviour that failed it.
		const std::string &LastError() const { return last_error_; }

	  private:
		class Node;

		const CommandRegistry &commands_;
		CommandRunner &runner_;
		HeadNode &head_;
		Status &status_;
		// Kept as long as the agent runs, because tasks can be loaded again; the same text is kept once.
		std::vector<Request> lines_;
		std::map<std::pair<std::string, bool>, std::int64_t> numbers_;
		std::string error_, last_error_;
	};
} // namespace bb
