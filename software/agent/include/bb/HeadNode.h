#pragma once
// BB as an MRS robot: the device tree and the robot controller that runs tasks on it.
//
// MRS fixes a tree once it is built, so a change of devices means Rebuild. That replaces the robot and its
// controller: never keep a reference to either across ticks, or renew it in Module::OnHeadRebuilt.
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <mrs/BuildError.h>
#include <mrs/device/DeviceRegistry.h>
#include <mrs/device/Robot.h>
#include <mrs/robot/RobotController.h>
#include <mrs/world/ProcessorCatalog.h>

namespace bb {
	// The Jetson as an MRS platform. Its ports come from the providers modules add; it has none of its own.
	class LocalPlatform : public MRS::Port::IPlatform {
	  public:
		// A source of ports, for example a USB scanner. PortTypes() must name its types if they are not built into MRS.
		void AddProvider(std::unique_ptr<MRS::Port::IPortProvider> provider) { providers_.push_back(std::move(provider)); }

		std::vector<MRS::Port::PortInfo> Scan() override;
		std::unique_ptr<MRS::Port::Port> Open(const MRS::Port::PortAssignment &assignment) override;
		std::vector<MRS::Port::PortType> PortTypes() const override;
		double Time() const override; // s since the agent started
		bool Step() override { return true; }

	  private:
		std::vector<std::unique_ptr<MRS::Port::IPortProvider>> providers_;
		const double start_ = Now();
		static double Now();
	};

	// A sensor that BB reaches over the network, so that no port scan finds it. Its settings are with the module that has its
	// class: nothing secret belongs here, because the device tree shows it.
	struct NetworkSensor {
		std::string name; // in the tree
		std::string type; // the key of its class in Devices()
		std::string text; // for people to read
	};

	// A view processor: what it reads and writes, and what came of that.
	struct ProcessorStatus {
		MRS::Environment::ProcessorDescriptor what;
		// Whether the robot has it. The others wait for a view that no sensor gives, or for a field that nothing writes.
		bool active = false;
		// Only of the processors that BB added; MRS does not tell about its own.
		bool timed = false;
		std::optional<double> last;    // s, when it read a view
		std::optional<double> seconds; // that it takes for a view, on average
	};

	class HeadNode {
	  public:
		HeadNode();

		// For Module::Setup: the device classes and ports that a definition can use.
		MRS::Device::DeviceRegistry &Devices() { return devices_; }
		LocalPlatform &Platform() { return platform_; }
		// The functions that F_X can name in tasks and behaviours (MRS spec 02 §8): those of MRS, and what modules add.
		MRS::Task::FunctionRegistry &Functions() { return functions_; }

		// A view processor (MRS spec 05) for every robot from now on: `make` is called at each build of the tree. The robot has
		// it when one of its devices gives a view that it subscribes to. For Module::Setup.
		void AddProcessor(std::function<std::unique_ptr<MRS::Environment::IViewProcessor>()> make) {
			processors_.push_back(std::move(make));
		}

		// One of those that the robot has, or null. Not to be kept, as Robot().
		const MRS::Environment::IViewProcessor *Processor(const std::string &name) const;
		// Those of MRS and those that modules added, also the ones that the robot has no use for.
		std::vector<ProcessorStatus> Processors() const;
		// Called with every view of every sensor, and the time on the controller's clock, before the processors get it.
		void SetViewListener(std::function<void(const MRS::Environment::View &, double)> f) { on_view_ = std::move(f); }

		// Puts it into every tree that the device module makes. For Module::Setup.
		void AddNetworkSensor(NetworkSensor sensor) { network_sensors_.push_back(std::move(sensor)); }
		const std::vector<NetworkSensor> &NetworkSensors() const { return network_sensors_; }

		// Replaces the tree with the one in `definition` (.mrsd text, MRS spec 04). The head node in it needs a parameter
		// `id` of at least 1. Throws MRS::BuildError for a bad definition, and keeps the tree it had. Throws
		// std::logic_error while Busy().
		void Rebuild(const std::string &definition);
		// A task is on the controller, so the tree has to stay. Paused tasks count.
		bool Busy() const;
		// Takes a task back from the controller, as RobotController::CancelTask does, and lets the actuators notice at once.
		bool CancelTask(const std::string &id);
		const std::string &Definition() const { return definition_; }
		// Replaces the behaviours that can make a task's start condition true (MRS spec 03 §7). They stay after a Rebuild.
		void SetLibrary(MRS::Task::BehaviourLibrary library);

		// Valid until the next Rebuild.
		MRS::Device::Robot &Robot() { return *robot_; }
		MRS::Robot::RobotController &Controller() { return *controller_; }

		// For the agent.
		void SetRebuiltCallback(std::function<void()> f) { rebuilt_ = std::move(f); }
		void Tick();

	  private:
		void Build(const std::string &definition);

		MRS::Device::DeviceRegistry devices_;
		LocalPlatform platform_;
		MRS::Task::FunctionRegistry functions_;
		MRS::Task::BehaviourLibrary library_;
		std::vector<std::function<std::unique_ptr<MRS::Environment::IViewProcessor>()>> processors_;
		std::vector<NetworkSensor> network_sensors_;
		std::function<void(const MRS::Environment::View &, double)> on_view_;
		MRS::Environment::ProcessorCatalog catalog_; // of the last build
		std::string definition_;
		std::unique_ptr<MRS::Device::Robot> robot_;
		std::unique_ptr<MRS::Robot::RobotController> controller_; // refers to *robot_
		std::function<void()> rebuilt_;
	};
} // namespace bb
