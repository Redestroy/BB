// show, play, exec and api. Not implemented yet.
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		class BasicModule : public Module {};
	} // namespace

	std::unique_ptr<Module> MakeBasicModule() {
		return std::make_unique<BasicModule>();
	}
} // namespace bb
