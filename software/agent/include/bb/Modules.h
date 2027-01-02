#pragma once
#include <memory>
#include <vector>

#include "bb/Module.h"

namespace bb {
	std::unique_ptr<Module> MakeCoreModule();      // agent/commands/CoreModule.cpp: help, status
	std::unique_ptr<Module> MakeBasicModule();     // agent/commands/BasicModule.cpp: show, play, exec, api
	std::unique_ptr<Module> MakeTaskModule();      // agent/tasks/TaskModule.cpp: task ...
	std::unique_ptr<Module> MakeBehaviourModule(); // agent/tasks/BehaviourModule.cpp: behaviour ...
	std::unique_ptr<Module> MakeDeviceModule();    // devices/DeviceModule.cpp: tree, scan
	std::unique_ptr<Module> MakeAudioModule();     // audio/AudioModule.cpp: hear
	std::unique_ptr<Module> MakeCameraModule();    // camera/CameraModule.cpp: see, camera
	std::unique_ptr<Module> MakeFaceModule();      // agent/face/FaceModule.cpp: emote
	std::unique_ptr<Module> MakeLlmModule();       // agent/llm/LlmModule.cpp: do, yes, ask, llm ...
	std::unique_ptr<Module> MakeVoiceModule();     // voice/VoiceModule.cpp: listen
	std::unique_ptr<Module> MakeWorldModule();     // world/WorldModule.cpp: sensors, processors, world
	std::unique_ptr<Module> MakeHardwareModule();  // world/HardwareModule.cpp: actuators, storage, communication

	// Every module, in the order they are set up, started and ticked.
	std::vector<std::unique_ptr<Module>> MakeModules();
} // namespace bb
