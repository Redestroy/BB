// The task commands. They join the two parts: TaskReader makes tasks from text, TaskRunner runs them.
#include "TaskRunner.h"
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		std::string Count(std::size_t n) {
			return std::to_string(n) + (n == 1 ? " task" : " tasks");
		}

		constexpr const char *kFromNetwork = "tasks from the network";

		class TaskModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				reader_ = std::make_unique<TaskReader>(agent.StepCommands(), agent.Head().Functions());
				runner_ = std::make_unique<TaskRunner>(agent);
				CommandRegistry &commands = agent.Commands();
				commands.Add({"task load", "FILE", "loads the MRS tasks in a file, in place of the ones before",
				              [this, &agent](const Call &c) { return Load(agent, c); }});
				commands.Add(
				    {"task add", "TASK", "adds a task written as an MRS task string", [this](const Call &c) { return Add(c); }});
				commands.Add(
				    {"task list", "", "lists the tasks and how they ended", [this](const Call &c) { return List(c); }, true});
				Simple(commands, "task start", "runs the tasks, from the first one", &TaskRunner::Start);
				Simple(commands, "task pause", "holds the active task", &TaskRunner::Pause);
				Simple(commands, "task resume", "goes on after a pause", &TaskRunner::Resume);
				Simple(commands, "task stop", "ends the active task and runs no more", &TaskRunner::Stop);
				commands.Add({"task select", "[NAME]", "chooses how the next task is picked; without a name, lists the ways",
				              [this](const Call &c) { return Select(c); }});
			}
			void OnHeadRebuilt(Agent &) override { runner_->OnHeadRebuilt(); }
			void Tick(Agent &, double t) override { runner_->Tick(t); }

		  private:
			// A command without arguments. What the runner throws becomes its error message.
			void Simple(CommandRegistry &commands, const std::string &name, const std::string &help, void (TaskRunner::*run)()) {
				commands.Add({name, "", help, [this, name, run](const Call &call) -> Outcome {
					              if (!call.args.empty())
						              return Result::Error("usage: " + name);
					              (runner_.get()->*run)();
					              return Result::Ok();
				              }});
			}

			Outcome Load(Agent &agent, const Call &call) {
				if (call.args.size() != (call.text.empty() ? 1u : 0u))
					return Result::Error("usage: task load FILE");
				TaskSet set;
				if (call.text.empty()) {
					const std::string file = agent.Path(call.args[0], call.network);
					set = reader_->FromFile(file, agent.IsAsset(file));
				} else
					set = reader_->FromText(call.text, kFromNetwork, call.network);
				const std::string count = Count(set.tasks.size());
				runner_->Load(std::move(set));
				return Result::Ok(count + " loaded");
			}

			Outcome Add(const Call &call) {
				if (call.args.empty() == call.text.empty())
					return Result::Error("usage: task add TASK");
				std::string text = call.text; // else the words again as one line: MRS text needs no quotes or line breaks
				for (const std::string &word : call.args)
					text += (text.empty() ? "" : " ") + word;
				TaskSet set = reader_->FromText(text, call.text.empty() ? "added tasks" : kFromNetwork, call.network);
				const std::string count = Count(set.tasks.size());
				runner_->Add(std::move(set));
				return Result::Ok(count + " added");
			}

			Outcome List(const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: task list");
				std::size_t count = 0;
				runner_->ForEach([&](const MRS::Task::Task &task, int depth, const std::string &state) {
					call.print(std::string(static_cast<std::size_t>(depth) * 2, ' ') + task.Id() + "  " + state);
					++count;
				});
				return Result::Ok(count ? "" : "no tasks are loaded");
			}

			Outcome Select(const Call &call) {
				if (call.args.size() > 1)
					return Result::Error("usage: task select [NAME]");
				if (call.args.size() == 1) {
					runner_->Select(call.args[0]);
					return Result::Ok();
				}
				for (const auto &selector : runner_->Selectors())
					call.print(selector->Name() + "  " + selector->Help() +
					           (selector.get() == &runner_->Selector() ? " (in use)" : ""));
				return Result::Ok();
			}

			std::unique_ptr<TaskReader> reader_; // before the runner, which holds its tasks
			std::unique_ptr<TaskRunner> runner_;
		};
	} // namespace

	std::unique_ptr<Module> MakeTaskModule() {
		return std::make_unique<TaskModule>();
	}
} // namespace bb
