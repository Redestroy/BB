// The port scan and BB's device tree; writes Status::devices. Not implemented yet.
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		class DeviceModule : public Module {};
	} // namespace

	std::unique_ptr<Module> MakeDeviceModule() {
		return std::make_unique<DeviceModule>();
	}
} // namespace bb
