#pragma once
// A module: one part of the agent, with its commands and its work in every tick. Modules.cpp lists them.
//
// Everything runs on the agent's one thread, so modules need no locks and must never block.
namespace bb {
	class Agent;

	class Module {
	  public:
		virtual ~Module() = default;

		// Once, before the first device tree is built: add commands, MRS device classes and port providers here.
		virtual void Setup(Agent &agent) { (void)agent; }
		// After every build of the device tree, the first one included: the robot and its controller are new.
		virtual void OnHeadRebuilt(Agent &agent) { (void)agent; }
		// Once, after the first build, before the first tick.
		virtual void Start(Agent &agent) { (void)agent; }
		// About 20 times a second, after the robot controller's tick. t is in seconds since the agent started.
		virtual void Tick(Agent &agent, double t) { (void)agent, (void)t; }
		// Once, before the agent ends. Commands are already cancelled.
		virtual void Stop(Agent &agent) { (void)agent; }
	};
} // namespace bb
