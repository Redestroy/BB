#pragma once
// Commands: what BB can be told to do, whichever way the command arrives.
//
// To add one, register it in a module's Setup (see Module.h):
//
//   agent.Commands().Add({"greet", "NAME", "says hello", [](const Call& call) -> Outcome {
//       if (call.args.size() != 1) return Result::Error("usage: greet NAME");
//       call.print("hello " + call.args[0]);
//       return Result::Ok();
//   }});
//
// The agent has one thread, so `run` must return within a few milliseconds. A command that takes longer returns a
// Job instead of a Result. For an external program that is StartProcess (Process.h).
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "bb/Protocol.h"

namespace bb {
	// Prints output lines. Text with line breaks becomes several lines; control characters other than tabs are removed.
	using Print = std::function<void(const std::string &text)>;

	// A command that is still running.
	class Job {
	  public:
		// Destroying an unfinished job cancels it.
		virtual ~Job() = default;
		// Called about 20 times a second, and must not block. Returns the result when the job has ended.
		virtual std::optional<Result> Poll(const Print &print) = 0;
	};

	using Outcome = std::variant<Result, std::unique_ptr<Job>>;

	// One use of a command.
	struct Call {
		std::vector<std::string> args; // the words after the command's name
		Source source = Source::CLI;
		Print print;
		std::string text;       // see Request in Protocol.h, as for `network`
		bool network = false;   // give it to Agent::Path for a file that the command names
		bool read_only = false; // only a `query` can get this, and it may then start no program
	};

	struct Command {
		std::string name;  // one or more words, for example "task load"; the longest matching name wins
		std::string usage; // the arguments, for example "FILE"
		std::string help;  // one line
		std::function<Outcome(const Call &)> run;
		bool query = false;    // only reads state: not reported as the last or a running command in Status
		bool in_tasks = false; // a task may use it as a step (TaskCommands.h)
		// Not in Status::activity, and no answer to what waits for a `yes`: for programs that ask all the time, and `listen`.
		bool quiet = false;
		// The argument is text that a person wrote, so a lone quote, as in "what's up", is not a mistake.
		bool free_text = false;
	};

	class CommandRegistry {
	  public:
		// Throws std::logic_error when the name is taken or not made of plain words.
		void Add(Command command);
		// The command a line starts with; `args` gets the words after its name. Null when there is none.
		const Command *Find(const std::vector<std::string> &words, std::vector<std::string> &args) const;
		// Every command, by name.
		const std::map<std::string, Command> &All() const { return commands_; }

	  private:
		std::map<std::string, Command> commands_;
	};
} // namespace bb
