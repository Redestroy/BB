#include "bb/Agent.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "bb/Config.h"
#include "bb/Process.h"

namespace bb {
	namespace {
		// Follows links first.
		bool IsIn(const std::string &path, const std::string &folder_path) {
			std::error_code error;
			const auto folder = std::filesystem::canonical(folder_path, error);
			if (error)
				return false;
			const auto file = std::filesystem::weakly_canonical(path, error);
			return !error && std::mismatch(folder.begin(), folder.end(), file.begin(), file.end()).first == folder.end();
		}
	} // namespace

	Agent::Agent(std::string config_dir, std::vector<std::unique_ptr<Module>> modules)
	    : config_dir_(std::move(config_dir)), assets_dir_(DefaultAssetsFolder()), photos_dir_(DefaultPhotosFolder()),
	      modules_(std::move(modules)), runner_(commands_, status_), task_commands_(commands_, runner_, head_, status_) {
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

	std::string Agent::Path(const std::string &path, bool network) const {
		std::string full = path;
		if (path.empty() || path[0] != '/') {
			full = config_dir_ + "/" + path;
			for (const auto &[name, folder] :
			     {std::pair<std::string, std::string>{"assets/", assets_dir_}, {"photos/", photos_dir_}})
				if (path.compare(0, name.size(), name) == 0)
					full = folder + "/" + path.substr(name.size());
		}
		if (!network || IsIn(full, config_dir_) || IsIn(full, assets_dir_) || IsIn(full, photos_dir_))
			return full;
		// The message is the same whether the file exists or not.
		throw std::runtime_error("a command from the network can use only files in BB's config, assets or photos folder");
	}

	bool Agent::IsAsset(const std::string &full_path) const {
		return IsIn(full_path, assets_dir_);
	}

	std::string Agent::ReadFile(const std::string &path) const {
		const std::string full = Path(path);
		std::ifstream in(full, std::ios::binary);
		std::ostringstream text;
		if (!in || !(text << in.rdbuf()))
			throw std::runtime_error("cannot read " + full);
		return text.str();
	}

	bool Agent::Show(ShownPicture picture) {
		if (picture.jpeg.size() > kMostShown)
			return false;
		shown_ = std::move(picture);
		++status_.looks;
		return true;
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
