// What the face on the display needs from the agent: how the machine is doing, and `emote`.
// Writes Status::metrics and Status::face. Which face goes with which state is up to the display (software/display).
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>

#include "Faces.h"
#include "bb/Agent.h"
#include "bb/Modules.h"
#include "bb/Text.h"

namespace bb {
	std::vector<std::string> FaceNames(const Agent &agent) {
		std::vector<std::string> names;
		for (const std::string &line : CleanLines(agent.ReadFile("face.txt"))) {
			std::istringstream words(line);
			std::string kind, name;
			words >> kind >> name;
			if (kind == "expression")
				names.push_back(name);
		}
		return names;
	}

	namespace {
		namespace fs = std::filesystem;

		// The hottest sensor of the processor. The others on the Jetson say little: one always reads 100 degrees.
		std::optional<int> Temperature(const fs::path &root) {
			std::optional<int> hottest;
			std::error_code error;
			for (const auto &zone : fs::directory_iterator(root / "sys/class/thermal", error)) {
				std::string type;
				std::ifstream(zone.path() / "type") >> type;
				std::transform(type.begin(), type.end(), type.begin(), [](unsigned char c) { return std::tolower(c); });
				long value = 0; // thousandths of a degree
				if ((type.find("cpu") != std::string::npos || type == "x86_pkg_temp") &&
				    std::ifstream(zone.path() / "temp") >> value)
					hottest = std::max(hottest.value_or(-273), static_cast<int>(value / 1000));
			}
			return hottest;
		}

		// The part of the memory that programs can still get, in percent.
		std::optional<int> Memory(const fs::path &root) {
			std::ifstream file(root / "proc/meminfo");
			double total = 0, available = -1;
			for (std::string line; std::getline(file, line);) {
				std::istringstream words(line);
				std::string name;
				double kilobytes = 0;
				words >> name >> kilobytes;
				if (name == "MemTotal:")
					total = kilobytes;
				else if (name == "MemAvailable:")
					available = kilobytes;
			}
			if (total <= 0 || available < 0)
				return std::nullopt;
			return static_cast<int>(100 * available / total);
		}

		class FaceModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				if (const char *root = std::getenv("BB_SCAN_ROOT"))
					root_ = root;
				agent.Commands().Add({"emote", "[FACE]", "shows a face; without FACE, the one that matches BB's state",
				                      [&agent](const Call &c) { return Emote(agent, c); }, false, true});
			}

			void Tick(Agent &agent, double t) override {
				if (t < next_)
					return;
				next_ = t + 2;
				MetricsStatus &metrics = agent.State().metrics;
				metrics.temperature = Temperature(root_);
				metrics.memory = Memory(root_);
				// metrics.battery: goes here once a battery is connected.
			}

		  private:
			static Outcome Emote(Agent &agent, const Call &call) {
				if (call.args.size() > 1)
					return Result::Error("usage: emote [FACE]");
				if (call.args.empty()) {
					agent.State().face.clear();
					return Result::Ok();
				}
				std::string names;
				for (const std::string &name : FaceNames(agent)) {
					if (name == call.args[0]) {
						agent.State().face = name;
						return Result::Ok();
					}
					names += (names.empty() ? "" : ", ") + name;
				}
				return Result::Error("no face '" + call.args[0] + "'; there is " + names);
			}

			fs::path root_ = "/";
			double next_ = 0;
		};
	} // namespace

	std::unique_ptr<Module> MakeFaceModule() {
		return std::make_unique<FaceModule>();
	}
} // namespace bb
