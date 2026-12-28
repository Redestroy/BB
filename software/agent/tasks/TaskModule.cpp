// The task commands and the task runner; writes Status::task. Not implemented yet.
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		class TaskModule : public Module {};
	} // namespace

	std::unique_ptr<Module> MakeTaskModule() {
		return std::make_unique<TaskModule>();
	}
} // namespace bb
