#include "bb/Modules.h"

namespace bb {
	std::vector<std::unique_ptr<Module>> MakeModules() {
		std::vector<std::unique_ptr<Module>> modules;
		modules.push_back(MakeCoreModule());
		modules.push_back(MakeDeviceModule());
		modules.push_back(MakeBasicModule());
		modules.push_back(MakeTaskModule());
		return modules;
	}
} // namespace bb
