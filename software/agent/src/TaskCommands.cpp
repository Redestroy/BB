#include "bb/TaskCommands.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>

#include "bb/DeviceState.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		constexpr std::size_t kOutputLines = 10;
		constexpr std::size_t kOutputWidth = 200; // bytes

		// Cuts a long line, but not inside a UTF-8 character.
		std::string Shorten(const std::string &line) {
			if (line.size() <= kOutputWidth)
				return line;
			std::size_t end = kOutputWidth;
			while (end > 0 && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80)
				--end;
			return line.substr(0, end) + "...";
		}
	} // namespace

	// Runs one command at a time, as an MRS task does its actions.
	class TaskCommands::Node : public MRS::Device::Actuator, public ActuatorState {
	  public:
		explicit Node(TaskCommands &owner) : owner_(owner) {}
		~Node() override { Cancel(); }

		// MRS calls this in every tick until it returns something other than RUNNING.
		MRS::Device::ActionStatus Apply(const MRS::Device::Action &action, double) override {
			const auto number = static_cast<std::int64_t>(action.arg);
			if (action.code != kRunAction || !owner_.Find(number))
				return MRS::Device::ActionStatus::REJECTED;
			const std::string task = owner_.head_.Controller().Executor().StackLabels(true).back();
			if (run_ && (run_->number != number || run_->task != task))
				Cancel();
			if (!run_)
				Start(number, task);
			if (!run_->result)
				return MRS::Device::ActionStatus::RUNNING;
			const Result result = *run_->result;
			run_.reset();
			if (result.ok)
				return MRS::Device::ActionStatus::DONE;
			owner_.error_ = owner_.last_error_ = result.message;
			return MRS::Device::ActionStatus::FAILED;
		}

		// After the tasks in every tick, and when a task is taken back. A paused task is still on the stack.
		void Update(double) override {
			owner_.error_.clear();
			if (!run_)
				return;
			const auto tasks = owner_.head_.Controller().Executor().StackLabels(true);
			if (std::find(tasks.begin(), tasks.end(), run_->task) == tasks.end())
				Cancel();
		}
		void Safe(double) override { Cancel(); }

		std::vector<ActuatorAction> Actions() const override {
			std::string names;
			for (const auto &entry : owner_.commands_.All())
				if (entry.second.in_tasks)
					names += (names.empty() ? "" : ", ") + entry.first;
			return {{std::string(kRunAction) + " \"COMMAND\"", names}};
		}
		std::string Busy() const override {
			const std::string *line = run_ ? owner_.Find(run_->number) : nullptr;
			return line ? "runs " + CleanLine(*line) : "";
		}

	  protected:
		void OnConfigure() override { Declare(MRS::Device::Capability::Act(kRunAction)); }

	  private:
		struct Run {
			std::int64_t number;
			std::string task; // the innermost task that runs it
			std::uint64_t id = 0;
			std::optional<Result> result;
		};

		void Start(std::int64_t number, const std::string &task) {
			owner_.last_error_.clear();
			// Shared with the callback, which a cancelled command also calls.
			run_ = std::make_shared<Run>(Run{number, task, 0, {}});
			std::vector<std::string> &output = owner_.status_.task_output;
			run_->id = owner_.runner_.Run(
			    owner_.lines_[static_cast<std::size_t>(number - 1)],
			    [&output, first = true](const std::string &text) mutable {
				    if (first) // a command that prints nothing, such as show, leaves the output before it
					    output.clear();
				    first = false;
				    if (output.size() == kOutputLines)
					    output.erase(output.begin());
				    output.push_back(Shorten(text));
			    },
			    [run = run_](const Result &result) { run->result = result; });
		}

		void Cancel() {
			if (run_ && !run_->result)
				owner_.runner_.Cancel(run_->id);
			run_.reset();
		}

		TaskCommands &owner_;
		std::shared_ptr<Run> run_;
	};

	TaskCommands::TaskCommands(const CommandRegistry &commands, CommandRunner &runner, HeadNode &head, Status &status)
	    : commands_(commands), runner_(runner), head_(head), status_(status) {
		head.Devices().Add("commands.bb", [this] { return std::make_unique<Node>(*this); });
	}

	std::int64_t TaskCommands::Add(const std::string &line, bool network) {
		const auto known = numbers_.find({line, network});
		if (known != numbers_.end())
			return known->second;
		std::vector<std::string> args;
		const Command *command = nullptr;
		try {
			command = commands_.Find(SplitWords(line), args);
		} catch (const std::exception &e) {
			throw std::runtime_error(std::string(kRunAction) + " \"" + CleanLine(line) + "\": " + e.what());
		}
		if (!command || !command->in_tasks) {
			std::string names;
			for (const auto &entry : commands_.All())
				if (entry.second.in_tasks)
					names += (names.empty() ? "" : ", ") + entry.first;
			throw std::runtime_error(std::string(kRunAction) + " \"" + CleanLine(line) +
			                         "\": a task can use only these commands: " + names);
		}
		lines_.push_back({line, Source::TASK, {}, false, network});
		const auto number = static_cast<std::int64_t>(lines_.size());
		numbers_.emplace(std::make_pair(line, network), number);
		return number;
	}

	const std::string *TaskCommands::Find(std::int64_t number) const {
		return number >= 1 && number <= static_cast<std::int64_t>(lines_.size())
		           ? &lines_[static_cast<std::size_t>(number - 1)].line
		           : nullptr;
	}
} // namespace bb
