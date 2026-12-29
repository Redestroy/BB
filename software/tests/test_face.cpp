// What the agent tells the face: metrics and `emote`.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "bb/Agent.h"
#include "bb/Modules.h"

namespace fs = std::filesystem;

namespace {
	struct Root {
		fs::path path = fs::temp_directory_path() / ("bb-face-" + std::to_string(getpid()));
		Root() {
			fs::remove_all(path);
			fs::create_directories(path);
			setenv("BB_SCAN_ROOT", path.c_str(), 1);
		}
		~Root() { fs::remove_all(path); }
		void Write(const std::string &file, const std::string &text) {
			fs::create_directories((path / file).parent_path());
			std::ofstream(path / file) << text;
		}
	};

	bb::Result Run(bb::Agent &agent, const std::string &line, bb::Source source = bb::Source::CLI) {
		bb::Result result;
		agent.Runner().Run(line, source, {}, [&](const bb::Result &r) { result = r; });
		return result;
	}
	const std::string kConfig = std::string(BB_SOURCE_DIR) + "/config";
} // namespace

TEST_CASE("the metrics come from the processor's sensor and the available memory") {
	Root root;
	root.Write("sys/class/thermal/thermal_zone0/type", "PMIC-Die\n");
	root.Write("sys/class/thermal/thermal_zone0/temp", "100000\n");
	root.Write("sys/class/thermal/thermal_zone1/type", "CPU-therm\n");
	root.Write("sys/class/thermal/thermal_zone1/temp", "38500\n");
	root.Write("proc/meminfo", "MemTotal:  2000000 kB\nMemFree:  100000 kB\nMemAvailable:  1100000 kB\n");
	bb::Agent agent(kConfig, bb::MakeModules());
	agent.Tick();
	CHECK(agent.State().metrics.temperature == 38);
	CHECK(agent.State().metrics.memory == 55);
	CHECK_FALSE(agent.State().metrics.battery.has_value());
}

TEST_CASE("what cannot be measured is empty") {
	Root root;
	bb::Agent agent(kConfig, bb::MakeModules());
	agent.Tick();
	CHECK_FALSE(agent.State().metrics.temperature.has_value());
	CHECK_FALSE(agent.State().metrics.memory.has_value());
	CHECK(agent.State().fault.empty());
}

TEST_CASE("emote takes the faces in face.txt, also in tasks") {
	Root root;
	bb::Agent agent(kConfig, bb::MakeModules());
	CHECK(Run(agent, "emote whistle").ok);
	CHECK(agent.State().face == "whistle");
	const bb::Result unknown = Run(agent, "emote nobody");
	CHECK_FALSE(unknown.ok);
	CHECK(unknown.message.find("whistle") != std::string::npos);
	CHECK(agent.State().face == "whistle");
	CHECK(Run(agent, "emote", bb::Source::TASK).ok);
	CHECK(agent.State().face.empty());
}
