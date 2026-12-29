#pragma once
// A harness that runs a set of MRS tasks on the head node, for trying tasks out, and reports into Status::task.
//
// It stands outside the MRS controller and only uses its public functions. It does not know where tasks come from: it
// gets them as a TaskSet (TaskReader.h). The waiting tasks stay here and the controller gets one at a time, so that a
// TaskSelector can choose.
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <mrs/task/Task.h>
#include <mrs/task/TaskExecutor.h>

#include "TaskReader.h"
#include "TaskSelector.h"
#include "bb/Agent.h"

namespace bb {
	class TaskRunner {
	  public:
		explicit TaskRunner(Agent &agent, TaskSelectors selectors = MakeTaskSelectors());

		// These throw std::runtime_error, with a message for the user, when they cannot do it; nothing has changed then.
		void Load(TaskSet set); // replaces the set
		void Add(TaskSet set);  // adds to the set, also while it runs
		// Runs the set from the beginning, or only the tasks added since it finished.
		void Start();
		void Pause();
		void Resume();
		// Ends the active task. The next Start begins again.
		void Stop();
		void Select(const std::string &name);

		const TaskSelectors &Selectors() const { return selectors_; }
		const TaskSelector &Selector() const { return *selector_; }
		// Every task and subtask, depth first.
		void ForEach(const std::function<void(const MRS::Task::Task &, int depth, const std::string &state)> &f) const;

		// For the module.
		void OnHeadRebuilt();
		void Tick(double t);

	  private:
		using Task = MRS::Task::Task;
		using Tasks = std::vector<std::unique_ptr<Task>>;
		struct State {
			MRS::Task::TaskState state = MRS::Task::TaskState::NEW;
			MRS::Task::FailReason reason = MRS::Task::FailReason::NONE;
			std::string error; // why it failed, when there is more to say than the reason
		};

		void OnTaskEvent(const MRS::Task::TaskEvent &event);
		std::string BehaviourError() const;
		std::string PoolState(const State &state) const;
		void CheckNoSafetyBehaviour();
		void Publish();
		void PublishActive();

		Agent &agent_;
		TaskSelectors selectors_;
		TaskSelector *selector_;

		Tasks tasks_;                         // the set as loaded; the controller gets copies
		std::map<std::string, State> states_; // of every task and subtask that was started, by id
		std::string active_;                  // the task on the controller, or empty
		std::string failed_at_;               // the innermost subtask of the failure being reported
		std::string behaviour_error_;         // of that failure, when a behaviour caused it
		bool restart_ = false;                // stopped, so the next Start begins again
	};
} // namespace bb
