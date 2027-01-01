#include "bb/HeadNode.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace bb {
	namespace {
		using MRS::Environment::IViewProcessor;
		using MRS::Environment::View;
		using MRS::Environment::Worldview;

		// Numbers of each scalar field that MRS keeps: a minute of one that is written in every tick.
		constexpr std::size_t kHistory = 1200;
		constexpr double kWeight = 0.1; // of the last view in the average time

		// Passes everything on to a processor, and measures how long it takes.
		class TimedProcessor : public IViewProcessor {
		  public:
			explicit TimedProcessor(std::unique_ptr<IViewProcessor> inner) : inner_(std::move(inner)) {}
			std::string Name() const override { return inner_->Name(); }
			std::vector<std::string> Subscriptions() const override { return inner_->Subscriptions(); }
			std::vector<std::string> Provides() const override { return inner_->Provides(); }
			std::vector<MRS::Environment::Offer> Offers() const override { return inner_->Offers(); }
			std::vector<std::string> Needs() const override { return inner_->Needs(); }
			std::vector<std::pair<std::string, std::string>> Optional() const override { return inner_->Optional(); }
			void Process(const View &view, Worldview &world, double t) override {
				const auto start = std::chrono::steady_clock::now();
				inner_->Process(view, world, t);
				const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
				seconds_ = seconds_ ? *seconds_ + kWeight * (took - *seconds_) : took;
				last_ = t;
			}
			void Tick(Worldview &world, double t) override { inner_->Tick(world, t); }

			const IViewProcessor &Inner() const { return *inner_; }
			std::optional<double> Last() const { return last_; }
			std::optional<double> Seconds() const { return seconds_; }

		  private:
			std::unique_ptr<IViewProcessor> inner_;
			std::optional<double> last_, seconds_;
		};

		// Tells about every view.
		class Listener : public IViewProcessor {
		  public:
			using Function = std::function<void(const View &, double)>;
			Listener(std::vector<std::string> views, Function on_view) : views_(std::move(views)), on_view_(std::move(on_view)) {}
			std::string Name() const override { return "Listener"; }
			std::vector<std::string> Subscriptions() const override { return views_; }
			void Process(const View &view, Worldview &, double t) override { on_view_(view, t); }

		  private:
			std::vector<std::string> views_;
			Function on_view_;
		};
	} // namespace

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
		std::vector<std::unique_ptr<IViewProcessor>> processors;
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
		controller_->World().SetHistoryCapacity(kHistory);
		if (on_view_ && !robot->self.views.empty())
			controller_->Model().chain.Add(std::make_unique<Listener>(
			    std::vector<std::string>(robot->self.views.begin(), robot->self.views.end()), on_view_));
		for (auto &processor : processors) {
			const std::vector<std::string> views = processor->Subscriptions();
			if (std::any_of(views.begin(), views.end(),
			                [&](const std::string &view) { return robot->self.views.count(view) > 0; }))
				controller_->Model().chain.Add(std::make_unique<TimedProcessor>(std::move(processor)));
		}
		robot_ = std::move(robot);
		catalog_ = std::move(catalog);
	}

	const IViewProcessor *HeadNode::Processor(const std::string &name) const {
		const IViewProcessor *found = controller_->Model().chain.Find(name);
		const auto *timed = dynamic_cast<const TimedProcessor *>(found);
		return timed ? &timed->Inner() : found;
	}

	std::vector<ProcessorStatus> HeadNode::Processors() const {
		std::vector<ProcessorStatus> all;
		for (const auto &entry : catalog_.Entries()) {
			ProcessorStatus status;
			status.what = entry;
			const IViewProcessor *found = controller_->Model().chain.Find(entry.name);
			status.active = found != nullptr;
			if (const auto *timed = dynamic_cast<const TimedProcessor *>(found)) {
				status.timed = true;
				status.last = timed->Last();
				status.seconds = timed->Seconds();
			}
			all.push_back(std::move(status));
		}
		return all;
	}

	void HeadNode::Tick() {
		if (controller_)
			controller_->Tick(platform_.Time());
	}
} // namespace bb
