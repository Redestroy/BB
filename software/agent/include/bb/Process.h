#pragma once
// A job that runs an external program: a binary, an audio player, a download.
#include <memory>
#include <string>
#include <sys/types.h>
#include <vector>

#include "bb/Command.h"

namespace bb {
	struct ProcessSpec {
		std::vector<std::string> args; // the program, then its arguments; no shell is involved
		std::string directory;         // working directory, or empty for the agent's
		double timeout = 0.0;          // s; 0 for none
		std::string input;             // what the program reads from its standard input
	};

	// Starts the program and prints its output and error lines as they come. The result is ok when it exits with 0.
	// Cancelling the job, a timeout and the end of the agent stop the program and its children: SIGTERM, then SIGKILL
	// two seconds later. Throws std::runtime_error when the program cannot be started.
	std::unique_ptr<Job> StartProcess(const ProcessSpec &spec);

	// A program whose output is data, such as sound, for as long as this lives. Its error lines are kept apart. `timeout` has
	// no effect. The end of this stops the program as above.
	class ProcessStream {
	  public:
		// Throws std::runtime_error when the program cannot be started.
		explicit ProcessStream(const ProcessSpec &spec);
		~ProcessStream();
		ProcessStream(const ProcessStream &) = delete;
		ProcessStream &operator=(const ProcessStream &) = delete;

		// Adds what has come since the last call. False when the program has ended.
		bool Read(std::string &data);
		// The end of what it wrote to its error output, and the last line of that.
		std::string Errors() const;
		std::string Error() const;

	  private:
		pid_t pid_ = 0;
		int output_ = -1, errors_ = -1;
	};

	// For the agent's loop. Follows up on stopped programs; with `wait`, until all of them are gone.
	void ReapProcesses(bool wait = false);
} // namespace bb
