#pragma once
// The status record: everything a display needs to show what BB is doing.
//
// The agent owns one Status. Each part has one writer:
//   devices       the device module (software/devices)
//   task          the task module (software/agent/tasks)
//   message       commands that show text
//   task_output   the BB commands in tasks (agent/src/TaskCommands.cpp)
//   the rest      the agent itself
// Displays read it with Client::GetStatus, or the command `status raw`.
#include <string>
#include <vector>

namespace bb {
	enum class AgentState { IDLE, BUSY, PAUSED };
	enum class TaskState { STOPPED, RUNNING, PAUSED };

	// One node of the device tree. The list is depth first, and `depth` gives the tree: the head node is 0.
	struct DeviceStatus {
		int depth = 0;
		std::string name;
		std::string type;        // for example "speaker"; "unknown" for a device BB does not recognise
		bool external = false;   // on a port marked external in hardware/jetson-ports.md
		bool is_virtual = false; // a fixed part inside BB, or a node with no hardware behind it
		bool available = true;
		std::string detail; // port, model or fault, for people to read
	};

	struct TaskStatus {
		TaskState state = TaskState::STOPPED;
		std::string set;               // the loaded task set, or empty
		std::string selection;         // the task selection algorithm in use, or empty
		std::vector<std::string> path; // the active task down to the active subtask, empty when none
		std::string action;            // what the active subtask is doing, for people to read
		int step = 0;                  // that action's number in the subtask, from 1; 0 when none
		int steps = 0;
		int waiting = 0; // tasks not started
		int succeeded = 0;
		int failed = 0;
		std::string last_result; // the last finished task and how it ended
	};

	// The last finished command that was not a query (Command::query).
	struct CommandStatus {
		std::string line; // empty when there was none
		std::string source;
		bool ok = true;
		std::string message;
	};

	struct Status {
		std::string version;
		double uptime = 0.0; // s
		AgentState state = AgentState::IDLE;
		std::string fault;                // a problem inside the agent, or empty
		std::string message;              // text to show on the display, or empty; may hold several lines
		std::vector<std::string> running; // command lines that have not finished
		CommandStatus last_command;
		TaskStatus task;
		std::vector<std::string> task_output; // the last lines from the last command in a task that printed any
		std::vector<DeviceStatus> devices;
	};

	const char *Name(AgentState state);
	const char *Name(TaskState state);

	// The record as lines of tab-separated fields, and back. Reading ignores unknown lines and missing fields, so an
	// older display works with a newer agent. Add new fields at the end of a line.
	std::vector<std::string> WriteStatus(const Status &status);
	Status ReadStatus(const std::vector<std::string> &lines);
} // namespace bb
