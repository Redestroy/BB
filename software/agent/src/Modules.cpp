#include "bb/Modules.h"

namespace bb {
	std::vector<std::unique_ptr<Module>> MakeModules() {
		std::vector<std::unique_ptr<Module>> modules;
		modules.push_back(MakeCoreModule());
		modules.push_back(MakeDeviceModule());
		modules.push_back(MakeAudioModule());
		modules.push_back(MakeCameraModule());
		modules.push_back(MakeBasicModule());
		modules.push_back(MakeTaskModule());
		modules.push_back(MakeBehaviourModule());
		modules.push_back(MakeFaceModule());
		modules.push_back(MakeLlmModule());
		modules.push_back(MakeVoiceModule());
		modules.push_back(MakeWorldModule());
		modules.push_back(MakeHardwareModule());
		return modules;
	}
} // namespace bb
