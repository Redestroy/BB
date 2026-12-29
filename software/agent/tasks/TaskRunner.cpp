#include "TaskRunner.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <stdexcept>

#include <mrs/task/TaskFactory.h>

#include "bb/Text.h"

namespace bb {
	namespace {
		using MRS::Task::FailReason;
		using MrsTask = MRS::Task::Task;
		using MrsState = MRS::Task::TaskState;

		// Pausing puts this task on top of the active one, which MRS then keeps as it is (MRS spec 03 §8.6). It sends
		// nothing to any device and never ends.
		const std::string kHoldId = "bb.hold";
		const char *kHold = "T: T_B bb.1 1 0 C_1 C_2 C_3 T_1/\nC_1: C_N/\nC_2: C_N/\nC_3: C_F/\n"
		                    "T_1: T_A 0 1 0 C_1 C_2 A_1/\nC_1: C_N/\nC_2: C_N/\nA_1: A_N/\n";

		bool Ended(MrsState state) {
			return state == MrsState::SUCCEEDED || state == MrsState::FAILED;
		}

		void Visit(const MrsTask &task, int depth, const std::function<void(const MrsTask &, int)> &f) {
			f(task, depth);
			if (const auto *complex = dynamic_cast<const MRS::Task::ComplexTask *>(&task))
				for (const auto &child : complex->Children())
					Visit(*child, depth + 1, f);
		}

		// `ids` and the ids of these tasks and their subtasks. Throws when one is missing or used twice.
		std::set<std::string> CollectIds(const std::vector<std::unique_ptr<MrsTask>> &tasks, std::set<std::string> ids) {
			for (const auto &root : tasks) {
				if (root->Id() == "0")
					throw std::runtime_error("a task needs an id, such as op.1, not 0; only its subtasks can have 0");
				Visit(*root, 0, [&](const MrsTask &task, int) {
					if (!ids.insert(task.Id()).second)
						throw std::runtime_error("the id " + task.Id() + " is already used");
				});
			}
			return ids;
		}

		std::string Explain(FailReason reason, const std::string &error) {
			if (!error.empty())
				return error;
			switch (reason) {
			case FailReason::NO_BEHAVIOUR:
				return "its start condition is false, and BB has no behaviour that makes it true";
			case FailReason::START_UNREACHABLE:
				return "its start condition stayed false";
			case FailReason::END_NOT_MET:
				return "its end condition is false";
			case FailReason::MISSING_FIELD:
				return "it needs a value that BB does not know";
			case FailReason::RUNTIME_CONDITION:
				return "a condition that must hold all the time became false";
			case FailReason::NO_ACTUATOR:
				return "no device takes its action";
			case FailReason::ACTUATOR_FAILED:
				return "a device could not do its action";
			case FailReason::IMPOSSIBLE:
				return "BB cannot do it, for example because a device is missing";
			default:
				return MRS::Task::FailReasonName(reason);
			}
		}

		std::string Number(double value) {
			char text[32];
			std::snprintf(text, sizeof text, "%g", value);
			return text;
		}

		std::string Describe(const MRS::Task::TaskAction &action, const TaskCommands &commands) {
			if (action.Code() == kRunAction) {
				const std::string *line = commands.Find(static_cast<std::int64_t>(action.Action().arg));
				return line ? CleanLine(*line) : action.Code();
			}
			if (action.Code() == "A_W")
				return "wait " + Number(action.WaitSeconds()) + " s";
			const auto info = MRS::Device::FindAction(action.Code());
			if (!info)
				return action.Code(); // A_MAP and A_FN: several actions, or one computed while it runs
			std::string text = info->name;
			if (MRS::Device::IsIntegerLayout(info->layout)) {
				for (const std::int64_t value : MRS::Device::UnpackIntegers(info->layout, action.Action().arg))
					text += " " + std::to_string(value);
			} else {
				for (const double value : MRS::Device::UnpackReals(info->layout, action.Action().arg))
					text += " " + Number(value);
			}
			return text;
		}
	} // namespace

	TaskRunner::TaskRunner(Agent &agent, TaskSelectors selectors) : agent_(agent), selectors_(std::move(selectors)) {
		if (selectors_.empty())
			throw std::logic_error("no task selection algorithm");
		selector_ = selectors_.front().get();
		Publish();
	}

	void TaskRunner::Load(TaskSet set) {
		if (agent_.State().task.state != TaskState::STOPPED)
			throw std::runtime_error("tasks are running; stop them first");
		CollectIds(set.tasks, {});
		tasks_ = std::move(set.tasks);
		states_.clear();
		restart_ = false;
		agent_.State().task.set = set.name;
		agent_.State().task.last_result.clear();
		Publish();
	}

	void TaskRunner::Add(TaskSet set) {
		CollectIds(set.tasks, CollectIds(tasks_, {}));
		std::move(set.tasks.begin(), set.tasks.end(), std::back_inserter(tasks_));
		if (agent_.State().task.set.empty())
			agent_.State().task.set = set.name;
		Publish();
	}

	void TaskRunner::Start() {
		if (agent_.State().task.state == TaskState::PAUSED)
			throw std::runtime_error("the tasks are paused; use 'task resume', or 'task stop' to begin again");
		if (agent_.State().task.state == TaskState::RUNNING)
			throw std::runtime_error("the tasks are already running");
		if (tasks_.empty())
			throw std::runtime_error("no tasks are loaded");
		if (restart_ || agent_.State().task.waiting == 0) {
			states_.clear();
			agent_.State().task.last_result.clear();
		}
		restart_ = false;
		agent_.State().task.state = TaskState::RUNNING;
		Publish();
	}

	void TaskRunner::CheckNoSafetyBehaviour() {
		// The controller puts these on top of the active task. Whatever is done to the task would end them too.
		for (const std::string &label : agent_.Head().Controller().Executor().StackLabels(true))
			if (label.rfind("safety.", 0) == 0)
				throw std::runtime_error("the robot is busy with " + label + "; try again when that has ended");
	}

	void TaskRunner::Pause() {
		if (agent_.State().task.state != TaskState::RUNNING)
			throw std::runtime_error("no tasks are running");
		if (!active_.empty()) {
			CheckNoSafetyBehaviour();
			const MRS::Task::FunctionRegistry functions;
			auto hold = MRS::Task::TaskFactory(functions).BuildTasks(kHold);
			hold.at(0)->SetId(kHoldId);
			Publish(); // what is active stays in the status as it is now
			agent_.Head().Controller().Executor().Push(std::move(hold[0]));
		}
		agent_.State().task.state = TaskState::PAUSED;
	}

	void TaskRunner::Resume() {
		if (agent_.State().task.state != TaskState::PAUSED)
			throw std::runtime_error("the tasks are not paused");
		CheckNoSafetyBehaviour();
		auto &controller = agent_.Head().Controller();
		// MRS clears these fields then, but a behaviour that was paused still needs what it was called for.
		auto &world = controller.World();
		std::map<std::string, std::optional<MRS::Environment::WorldFieldEntry>> targets;
		for (const std::string &path : world.PathsWithPrefix("target."))
			targets[path] = world.Raw(path);
		controller.Executor().Withdraw(kHoldId, world);
		for (const auto &[path, value] : targets)
			world.Restore(path, value);
		agent_.State().task.state = TaskState::RUNNING;
		Publish();
	}

	void TaskRunner::Stop() {
		if (agent_.State().task.state == TaskState::STOPPED)
			throw std::runtime_error("no tasks are running");
		CheckNoSafetyBehaviour();
		auto &controller = agent_.Head().Controller();
		if (!active_.empty()) {
			agent_.Head().CancelTask(active_);
			agent_.State().task.last_result = active_ + " stopped";
			for (const auto &task : tasks_)
				if (task->Id() == active_)
					Visit(*task, 0, [&](const Task &t, int) { states_.erase(t.Id()); });
			active_.clear();
		}
		controller.Executor().Withdraw(kHoldId, controller.World()); // still there if the task had not begun
		agent_.State().task.state = TaskState::STOPPED;
		restart_ = true;
		Publish();
	}

	void TaskRunner::Select(const std::string &name) {
		for (const auto &selector : selectors_)
			if (selector->Name() == name) {
				selector_ = selector.get();
				return Publish();
			}
		throw std::runtime_error("there is no task selection '" + name + "'; 'task select' lists them");
	}

	void TaskRunner::ForEach(const std::function<void(const Task &, int, const std::string &)> &f) const {
		const bool paused = agent_.State().task.state == TaskState::PAUSED;
		for (const auto &root : tasks_) {
			const auto root_state = states_.find(root->Id());
			const bool root_ended = root_state != states_.end() && Ended(root_state->second.state);
			Visit(*root, 0, [&](const Task &task, int depth) {
				const auto it = states_.find(task.Id());
				std::string state = root_ended ? "skipped" : "waiting";
				if (it != states_.end()) {
					if (it->second.state == MrsState::SUCCEEDED)
						state = "succeeded";
					else if (it->second.state == MrsState::FAILED)
						state = "failed: " + Explain(it->second.reason, it->second.error);
					else
						state = paused ? "paused" : "running";
				}
				f(task, depth, state);
			});
		}
	}

	std::string TaskRunner::PoolState(const State &state) const {
		return state.state == MrsState::NEW         ? "AVAILABLE"
		       : state.state == MrsState::SUCCEEDED ? "DONE"
		       : state.state == MrsState::FAILED    ? "FAILED"
		                                            : "ACTIVE";
	}

	void TaskRunner::OnHeadRebuilt() {
		auto &controller = agent_.Head().Controller();
		controller.SetTaskListener([this](const MRS::Task::TaskEvent &event, double) { OnTaskEvent(event); });
		// Lets a condition ask how another task of the set ended (C_S, MRS spec 03 §4).
		controller.Executor().SetPoolState([this](const std::string &id) -> std::optional<std::string> {
			const auto it = states_.find(id);
			if (it != states_.end())
				return PoolState(it->second);
			bool known = false;
			ForEach([&](const Task &task, int, const std::string &) { known = known || task.Id() == id; });
			return known ? std::optional<std::string>(PoolState({})) : std::nullopt;
		});
	}

	// The listener does not hear of behaviours, but the log has them. A task fails in a later tick than its behaviour; when
	// both fail in the same tick, the task's own runtime condition ended them.
	std::string TaskRunner::BehaviourError() const {
		const auto &log = agent_.Head().Controller().TaskLog();
		if (log.empty())
			return "";
		std::size_t i = log.size() - 1; // the task that fails now
		while (i > 0 && log[i - 1].event.behaviour && log[i - 1].event.state == MrsState::FAILED && log[i - 1].t < log[i].t)
			--i;
		if (i == log.size() - 1)
			return "";
		const FailReason reason = log[i].event.reason;
		return "its behaviour " + log[i].event.task_id +
		       " failed: " + Explain(reason, reason == FailReason::ACTUATOR_FAILED ? agent_.StepCommands().LastError() : "");
	}

	void TaskRunner::OnTaskEvent(const MRS::Task::TaskEvent &event) {
		if (event.task_id == kHoldId || event.behaviour || active_.empty())
			return;
		// A failure goes up from the subtask to the task, one event each.
		if (event.state != MrsState::FAILED) {
			failed_at_.clear();
		} else if (failed_at_.empty()) {
			failed_at_ = event.task_id;
			behaviour_error_ = BehaviourError();
		}
		std::string error;
		if (event.state == MrsState::FAILED)
			error = !behaviour_error_.empty()                     ? behaviour_error_
			        : event.reason == FailReason::ACTUATOR_FAILED ? agent_.StepCommands().Error()
			                                                      : "";
		states_[event.task_id] = {event.state, event.reason, error};
		if (event.task_id != active_ || !Ended(event.state))
			return;
		std::string &result = agent_.State().task.last_result;
		if (event.state == MrsState::SUCCEEDED)
			result = active_ + " succeeded";
		else
			result = active_ + " failed" + (failed_at_ == active_ ? "" : " at " + failed_at_) + ": " +
			         Explain(event.reason, states_[active_].error);
		active_.clear();
		failed_at_.clear();
	}

	void TaskRunner::Tick(double t) {
		if (agent_.State().task.state == TaskState::RUNNING && active_.empty()) {
			std::vector<const Task *> waiting;
			for (const auto &task : tasks_)
				if (!states_.count(task->Id()))
					waiting.push_back(task.get());
			auto &controller = agent_.Head().Controller();
			if (waiting.empty()) {
				agent_.State().task.state = TaskState::STOPPED;
			} else if (const auto choice = selector_->Select(waiting, controller.World(), t)) {
				const Task &task = *waiting.at(*choice);
				controller.AddTask(task.Clone());
				active_ = task.Id();
				states_[active_].state = MrsState::QUEUED;
			}
		}
		Publish();
	}

	void TaskRunner::Publish() {
		TaskStatus &status = agent_.State().task;
		status.selection = selector_->Name();
		status.waiting = status.succeeded = status.failed = 0;
		for (const auto &task : tasks_) {
			const auto it = states_.find(task->Id());
			if (it == states_.end())
				++status.waiting;
			else if (it->second.state == MrsState::SUCCEEDED)
				++status.succeeded;
			else if (it->second.state == MrsState::FAILED)
				++status.failed;
		}
		// While paused, the hold is on top of the active task, so what was active before stays in the status.
		if (status.state == TaskState::PAUSED && !active_.empty())
			return;
		status.path.clear();
		status.action.clear();
		status.step = status.steps = 0;
		if (!active_.empty())
			PublishActive();
	}

	void TaskRunner::PublishActive() {
		TaskStatus &status = agent_.State().task;
		const auto &executor = agent_.Head().Controller().Executor();
		status.path = executor.StackLabels(true);
		if (status.path.empty()) { // the controller takes it in the next round
			status.path = {active_};
			return;
		}
		const Task &top = *executor.Top();
		if (top.State() != MrsState::IN_PROGRESS) {
			status.action = "waiting for its start condition";
			return;
		}
		const auto *leaf = dynamic_cast<const MRS::Task::ATask *>(&top);
		if (const auto *behaviour = dynamic_cast<const MRS::Task::Behaviour *>(&top))
			leaf = &behaviour->Base();
		if (!leaf)
			return;
		// A_N only marks the end, so it is not a step.
		const auto &actions = leaf->Actions();
		const auto end = std::find_if(actions.begin(), actions.end(), [](const auto &a) { return a.Code() == "A_N"; });
		status.steps = static_cast<int>(end - actions.begin());
		if (status.steps == 0)
			return;
		const int index = std::min(static_cast<int>(executor.TopIterator()), status.steps - 1);
		status.step = index + 1;
		status.action = Describe(actions[static_cast<std::size_t>(index)], agent_.StepCommands());
	}
} // namespace bb
