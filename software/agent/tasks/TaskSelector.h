#pragma once
// Task selection: which waiting task runs next. To add an algorithm, write a TaskSelector and list it in
// MakeTaskSelectors; `task select NAME` then switches to it.
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <mrs/task/Task.h>
#include <mrs/world/Worldview.h>

namespace bb {
	class TaskSelector {
	  public:
		virtual ~TaskSelector() = default;
		virtual std::string Name() const = 0; // one word
		virtual std::string Help() const = 0; // one line
		// The index in `waiting` of the task to run now, or nothing to be asked again in the next round. Called only
		// when no task is active; `waiting` has at least one task, in the order they were loaded.
		virtual std::optional<std::size_t> Select(const std::vector<const MRS::Task::Task *> &waiting,
		                                          const MRS::Environment::Worldview &world, double t) = 0;
	};

	using TaskSelectors = std::vector<std::unique_ptr<TaskSelector>>;

	// Every algorithm; the first is the default.
	TaskSelectors MakeTaskSelectors();
} // namespace bb
