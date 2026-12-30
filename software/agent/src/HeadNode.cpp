#include "bb/HeadNode.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace bb {
	double LocalPlatform::Now() {
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}
	double LocalPlatform::Time() const {
		return Now() - start_;
	}

	std::vector<MRS::Port::PortInfo> LocalPlatform::Scan() {
		std::vector<MRS::Port::PortInfo> ports;
		for (const auto &provider : providers_)
			for (auto &port : provider->Scan())
				ports.push_back(std::move(port));
		return ports;
	}

	std::unique_ptr<MRS::Port::Port> LocalPlatform::Open(const MRS::Port::PortAssignment &assignment) {
		for (const auto &provider : providers_) {
			if (!provider->Offers(assignment.type))
				continue;
			if (auto port = provider->Open(assignment))
				return port;
		}
		return nullptr;
	}

	std::vector<MRS::Port::PortType> LocalPlatform::PortTypes() const {
		using MRS::Port::PortType;
		// The built-in types stay on the list without a provider: a node that needs one is then a fault, not a bad
		// definition.
		std::vector<PortType> types{PortType::GPIO, PortType::PWM, PortType::ADC, PortType::UART,    PortType::I2C, PortType::SPI,
		                            PortType::CAN,  PortType::UDP, PortType::TCP, PortType::MAVLINK, PortType::SIM};
		for (const auto &provider : providers_)
			for (const PortType &type : provider->PortTypes())
				types.push_back(type);
		return types;
	}

	HeadNode::HeadNode() {
		MRS::Device::RegisterBaseDevices(devices_);
		MRS::Task::RegisterUavFunctions(functions_);
	}

	bool HeadNode::Busy() const {
		return controller_ && !controller_->Idle();
	}

	bool HeadNode::CancelTask(const std::string &id) {
		const double t = platform_.Time();
		if (!controller_->CancelTask(id, t))
			return false;
		// Not left to the next tick: by then a task with the same id can have begun.
		robot_->blocks.actuators.Update(t);
		return true;
	}

	void HeadNode::SetLibrary(MRS::Task::BehaviourLibrary library) {
		library_ = std::move(library);
		if (controller_)
			controller_->Library() = library_;
	}

	void HeadNode::Rebuild(const std::string &definition) {
		if (Busy())
			throw std::logic_error("the device tree cannot change while a task is active");
		// The old tree goes first: it may hold ports that the new one opens.
		controller_.reset();
		robot_.reset();
		try {
			Build(definition);
		} catch (...) {
			if (!definition_.empty()) {
				Build(definition_);
				if (rebuilt_)
					rebuilt_();
			}
			throw;
		}
		definition_ = definition;
		if (rebuilt_)
			rebuilt_();
	}

	void HeadNode::Build(const std::string &definition) {
		// MRS takes only tasks whose fields the robot can provide, so it has to know what BB's own processors write.
		std::vector<std::unique_ptr<MRS::Environment::IViewProcessor>> processors;
		MRS::Environment::ProcessorCatalog catalog = MRS::Environment::ProcessorCatalog::Default();
		for (const auto &make : processors_) {
			processors.push_back(make());
			const auto described = MRS::Environment::ProcessorCatalog::FromProcessors({processors.back().get()});
			for (const auto &entry : described.Entries())
				catalog.Add(entry);
		}
		MRS::Device::BuildOptions options;
		options.catalog = &catalog;
		auto robot = std::make_unique<MRS::Device::Robot>(MRS::Device::BuildRobot(definition, devices_, platform_, options));
		MRS::Robot::ControllerConfig config;
		config.robot = "bb";
		controller_ = std::make_unique<MRS::Robot::RobotController>(*robot, library_, functions_, config);
		for (auto &processor : processors) {
			const std::vector<std::string> views = processor->Subscriptions();
			if (std::any_of(views.begin(), views.end(),
			                [&](const std::string &view) { return robot->self.views.count(view) > 0; }))
				controller_->Model().chain.Add(std::move(processor));
		}
		robot_ = std::move(robot);
	}

	void HeadNode::Tick() {
		if (controller_)
			controller_->Tick(platform_.Time());
	}
} // namespace bb
