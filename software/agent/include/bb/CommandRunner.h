#pragma once
// Runs command lines from any source: the socket, also for what came over the network, and tasks.
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "bb/Command.h"
#include "bb/Status.h"

namespace bb {
	class CommandRunner {
	  public:
		using Done = std::function<void(const Result &result)>;

		// Reports into status.running, status.last_command and status.activity.
		CommandRunner(const CommandRegistry &commands, Status &status) : commands_(commands), status_(status) {}

		// Starts a command line and returns its id. `done` is called exactly once: before Run returns for a command
		// that ends at once, else from a later Poll or Cancel. Never throws for a bad line; that is an error result.
		std::uint64_t Run(const Request &request, Print print, Done done);
		std::uint64_t Run(const std::string &line, Source source, Print print, Done done) {
			return Run(Request{line, source}, std::move(print), std::move(done));
		}
		// Stops a running command, which then ends with the error "cancelled". False when it has already ended.
		bool Cancel(std::uint64_t id);
		void CancelAll();
		// The ids of the running commands with this name.
		std::vector<std::uint64_t> Running(const std::string &command) const;

		void Poll();

		// How many commands that are not `quiet` came from there so far.
		std::uint64_t Count(Source source) const;

	  private:
		struct Entry {
			std::string name, line;
			Source source;
			bool query;
			Print print;
			Done done;
			std::shared_ptr<Job> job; // shared so that a job can be cancelled from inside its own Poll
		};
		void Finish(std::uint64_t id, const Result &result);
		void Report(const std::string &line, Source source, bool query, const Result &result);
		void UpdateRunning();

		const CommandRegistry &commands_;
		Status &status_;
		std::map<std::uint64_t, Entry> running_;
		std::map<Source, std::uint64_t> counts_;
		std::uint64_t next_id_ = 1;
	};
} // namespace bb
