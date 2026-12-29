#include "bb/Agent.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "bb/Process.h"

namespace bb {
	Agent::Agent(std::string config_dir, std::vector<std::unique_ptr<Module>> modules)
	    : config_dir_(std::move(config_dir)), modules_(std::move(modules)), runner_(commands_, status_),
	      task_commands_(commands_, runner_, head_, status_) {
		status_.version = BB_VERSION;
		head_.SetRebuiltCallback([this] {
			for (auto &module : modules_)
				module->OnHeadRebuilt(*this);
		});
		for (auto &module : modules_)
			module->Setup(*this);
		head_.Rebuild(ReadFile("bb.mrsd"));
		for (auto &module : modules_)
			module->Start(*this);
	}

	Agent::~Agent() {
		runner_.CancelAll();
		for (auto &module : modules_)
			module->Stop(*this);
		ReapProcesses(true);
	}

	std::string Agent::Path(const std::string &path) const {
		return !path.empty() && path[0] == '/' ? path : config_dir_ + "/" + path;
	}

	std::string Agent::ReadFile(const std::string &path) const {
		const std::string full = Path(path);
		std::ifstream in(full, std::ios::binary);
		std::ostringstream text;
		if (!in || !(text << in.rdbuf()))
			throw std::runtime_error("cannot read " + full);
		return text.str();
	}

	void Agent::Tick() {
		const double t = head_.Platform().Time();
		std::string fault;
		// One failing part must not end the agent or keep the others from working.
		const auto guard = [&](auto &&work) {
			try {
				work();
			} catch (const std::exception &e) {
				fault = e.what();
			}
		};
		guard([&] { head_.Tick(); });
		guard([&] { runner_.Poll(); });
		for (auto &module : modules_)
			guard([&] { module->Tick(*this, t); });
		ReapProcesses();

		if (!fault.empty() && fault != status_.fault)
			std::fprintf(stderr, "bb-agent: %s\n", fault.c_str());
		status_.fault = fault;
		status_.uptime = t;
		status_.state = status_.task.state == TaskState::PAUSED                                ? AgentState::PAUSED
		                : status_.task.state == TaskState::RUNNING || !status_.running.empty() ? AgentState::BUSY
		                                                                                       : AgentState::IDLE;
	}
} // namespace bb
