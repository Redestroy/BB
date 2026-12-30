// Behaviour libraries: the files they come from, and tasks that use them.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <thread>
#include <unistd.h>

#include "bb/Agent.h"
#include "bb/Modules.h"
#include "bb/Text.h"

namespace {
	namespace fs = std::filesystem;
	using Lines = std::vector<std::string>;
	using Strings = std::vector<std::string>;

	// An entry that repeats these actions until the condition it is called for is true.
	std::string Entry(const std::string &name, const std::string &fulfils, const Strings &actions, int priority = 10,
	                  const std::string &start = "C_N", const std::string &requirement = "") {
		std::string records;
		for (std::size_t i = 0; i < actions.size(); ++i)
			records += "A_" + std::to_string(i + 1) + ": " + actions[i] + "/\n";
		const std::string last = std::to_string(actions.size() + 1);
		return "B: B_E " + name + " " + fulfils + " any " + std::to_string(priority) + " T_1/\nT_1: T_B 0 1 0 C_1 C_2 C_3 " +
		       (requirement.empty() ? "" : "R_1 ") + "T_1/\nC_1: " + start + "/\nC_2: C_N/\nC_3: C_N/\n" + requirement +
		       "T_1: T_P 0 1 0 C_1 C_2 A_1.." + last + "/\nC_1: C_N/\nC_2: C_N/\n" + records + "A_" + last + ": A_N/\n";
	}
	// A task that ends as soon as its start condition is true.
	std::string Task(const std::string &id, const std::string &start) {
		return "T: T_A " + id + " 1 0 C_1 C_2 A_1/ C_1: " + start + "/ C_2: C_N/ A_1: A_N/";
	}

	struct Fixture {
		std::string folder;
		std::unique_ptr<bb::Agent> agent;

		Fixture() {
			char path[] = "/tmp/bb-behaviours-XXXXXX";
			REQUIRE(mkdtemp(path));
			folder = path;
			fs::create_directories(folder + "/config/behaviours");
			fs::create_directories(folder + "/assets/mine/deep");
			for (const char *file : {"bb.mrsd", "ports.txt"})
				fs::copy(std::string(BB_SOURCE_DIR) + "/config/" + file, folder + "/config");
			Write("config/commands.conf", "[program step]\nrun = sh -c \"echo step >> log\"\nfolder = " + folder +
			                                  "\n[program broken]\nrun = sh -c \"exit 3\"\n[player wav]\nrun = echo {file}\n");
			setenv("BB_SCAN_ROOT", folder.c_str(), 1); // a computer without devices
			setenv("BB_ASSETS", (folder + "/assets").c_str(), 1);
		}
		~Fixture() {
			agent.reset();
			fs::remove_all(folder);
		}
		void Begin() { agent = std::make_unique<bb::Agent>(folder + "/config", bb::MakeModules()); }

		void Write(const std::string &name, const std::string &text) { std::ofstream(folder + "/" + name) << text; }
		std::size_t Steps() {
			std::ifstream in(folder + "/log");
			std::size_t n = 0;
			for (std::string line; std::getline(in, line);)
				++n;
			return n;
		}
		const bb::TaskStatus &Task() { return agent->State().task; }

		bool Until(const std::function<bool()> &done) {
			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (!done()) {
				if (std::chrono::steady_clock::now() > end)
					return false;
				agent->Tick();
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
			}
			return true;
		}
		bb::Result Run(const std::string &line, Lines *lines = nullptr) {
			std::optional<bb::Result> result;
			agent->Runner().Run(
			    line, bb::Source::CLI,
			    [&](const std::string &text) {
				    if (lines)
					    lines->push_back(text);
			    },
			    [&](const bb::Result &r) { result = r; });
			REQUIRE(result.has_value());
			return *result;
		}
		Lines List() {
			Lines lines;
			CHECK(Run("behaviour list", &lines).ok);
			return lines;
		}
		void Start(const std::string &task) {
			const bb::Result added = Run("task add " + bb::JoinWords({task}));
			INFO(added.message);
			REQUIRE(added.ok);
			REQUIRE(Run("task start").ok);
		}
		// How the task ends.
		std::string Do(const std::string &task) {
			Start(task);
			REQUIRE(Until([&] { return Task().state == bb::TaskState::STOPPED; }));
			return Task().last_result;
		}
	};
} // namespace

TEST_CASE("BB's own behaviours wait for a time, and the example task uses one") {
	Fixture f;
	fs::copy(BB_SOURCE_DIR "/config/behaviours", f.folder + "/config/behaviours", fs::copy_options::recursive);
	f.Begin();
	CHECK(f.List() == Lines{"behaviours/wait.mrsb", "  wait  for C_W", "  wait_until  for C_T",
	                        "  wait_speech  for C_? audio.speech", "  wait_motion  for C_? camera.motion"});
	f.Start(Task("op.1", "C_W 0.3"));
	REQUIRE(f.Until([&] { return f.Task().path == Lines{"op.1", "wait"}; }));
	CHECK(f.Task().action == "wait 1 s");
	CHECK(f.agent->Head().Platform().Time() < 0.3);
	REQUIRE(f.Until([&] { return f.Task().state == bb::TaskState::STOPPED; }));
	CHECK(f.agent->Head().Platform().Time() >= 0.3);
	CHECK(f.Task().last_result == "op.1 succeeded");
	const auto soon = static_cast<long>(f.agent->Head().Platform().Time() * 1000) + 200;
	CHECK(f.Do(Task("op.2", "C_T " + std::to_string(soon))) == "op.2 succeeded");
	CHECK(f.agent->Head().Platform().Time() * 1000 >= soon);
	CHECK(f.Run("task load " BB_SOURCE_DIR "/config/tasks/behaviours.mrst").ok);
}

TEST_CASE("libraries come from both folders, at start and after 'behaviour load'") {
	Fixture f;
	f.Begin();
	CHECK(f.Run("behaviour list").message == "there are no behaviour libraries");
	CHECK(f.Do(Task("op.1", "C_W 0.1")) ==
	      "op.1 failed: its start condition is false, and BB has no behaviour that makes it true");

	f.Write("config/behaviours/b.mrsb", Entry("low", "C_W", {"A_RUN \"exec broken\""}, 1));
	f.Write("assets/mine/deep/a.mrsb", "@: MRS 0.1/\n" + Entry("high", "C_W", {"A_RUN \"exec step\"", "A_W 0.02"}, 2));
	f.Write("assets/.hidden.mrsb", "oops");
	f.Write("assets/notes.txt", "oops");
	CHECK(f.List().empty()); // not read yet
	CHECK(f.Run("behaviour load").message == "2 behaviours loaded from 2 files");
	const Lines both{"behaviours/b.mrsb", "  low  for C_W", "assets/mine/deep/a.mrsb", "  high  for C_W"};
	CHECK(f.List() == both);
	CHECK(f.Do(Task("op.2", "C_W 0.3")) == "op.2 succeeded"); // with the higher priority
	CHECK(f.Steps() >= 2);

	f.agent->Head().Rebuild(f.agent->Head().Definition()); // the library outlives the device tree
	CHECK(f.Do(Task("op.3", "C_W 0.1")) == "op.3 succeeded");
	f.agent.reset();
	f.Begin();
	CHECK(f.List() == both);
	CHECK(f.Do(Task("op.4", "C_W 0.1")) == "op.4 succeeded");

	f.Start(Task("op.5", "C_W 60"));
	CHECK(f.Run("behaviour load").message == "tasks are running; stop them first");
	CHECK(f.Run("task stop").ok);
	fs::remove(f.folder + "/assets/mine/deep/a.mrsb");
	CHECK(f.Run("behaviour load").message == "1 behaviour loaded from 1 file");
	CHECK_FALSE(f.Run("behaviour load x").ok);
	CHECK_FALSE(f.Run("behaviour list x").ok);
}

TEST_CASE("a file with a mistake is left out, and the others are loaded") {
	Fixture f;
	const std::string wait = Entry("wait", "C_W", {"A_W 0.01"});
	f.Write("config/behaviours/a.mrsb", wait);
	f.Write("assets/command.mrsb", Entry("fine", "C_T", {"A_W 1"}) + Entry("c", "C_W", {"A_RUN \"task stop\""}));
	f.Write("assets/empty.mrsb", "@: MRS 0.1/\n");
	f.Write("assets/function.mrsb", Entry("f", "C_P3", {"A_FN A_PXY F_1 F_2/\nF_1: F_X no_such 0/\nF_2: F_K 0"}));
	f.Write("assets/large.mrsb", std::string(1024 * 1024 + 1, ' '));
	f.Write("assets/name.mrsb", Entry("safety.land", "C_W", {"A_W 1"}));
	f.Write("assets/text.mrsb", "# comment\nB: B_E oops/\n");
	f.Write("assets/twice.mrsb", wait);
	fs::create_directory(f.folder + "/assets/folder.mrsb");
	f.Begin(); // they do not keep the agent from starting
	Lines errors;
	CHECK(f.Run("behaviour load", &errors).message ==
	      "8 files not loaded, because of mistakes; 1 behaviour loaded from the others");
	REQUIRE(errors.size() == 8);
	const Strings expected{"assets/command.mrsb: behaviour c: A_RUN \"task stop\": a task can use only these commands: ",
	                       "assets/empty.mrsb: there is no behaviour in it",
	                       "assets/folder.mrsb: there is no file ",
	                       "assets/function.mrsb: behaviour f: ",
	                       "assets/large.mrsb: ",
	                       "assets/name.mrsb: behaviour safety.land: ",
	                       "assets/text.mrsb: line 2: ",
	                       "assets/twice.mrsb: behaviour wait is already in behaviours/a.mrsb"};
	for (std::size_t i = 0; i < expected.size(); ++i) {
		INFO(errors[i]);
		CHECK(errors[i].rfind(expected[i], 0) == 0);
	}
	CHECK(f.List().size() == 2 + 2 * 8);
	CHECK(f.Do(Task("op.1", "C_W 0.1")) == "op.1 succeeded");
}

TEST_CASE("a task says which behaviour failed and why") {
	Fixture f;
	f.Write("assets/a.mrsb",
	        Entry("broken", "C_W", {"A_RUN \"exec broken\""}) + Entry("outer", "C_T", {"A_W 1"}, 10, "C_W 60") +
	            // Gives up after 0.1 s.
	            Entry("limited", "C_F", {"A_W 1"}, 10, "C_N", "R_1: R_C C_1/\nC_1: C_L 3 C_1/\nC_1: C_W 0.1/\n"));
	f.Begin();
	const std::string why = "its behaviour broken failed: ";
	const std::string result = f.Do(Task("op.1", "C_W 60"));
	CHECK(result.rfind("op.1 failed: " + why, 0) == 0);
	CHECK(result.find("3") != std::string::npos); // the exit code
	CHECK(f.Do(Task("op.2", "C_T 99999999")) == "op.2 failed: " + result.substr(13));
	CHECK(f.Do(Task("op.3", "C_F")) ==
	      "op.3 failed: its behaviour limited failed: a condition that must hold all the time became false");
	const std::string child = "T: T_S op.4 1 0 C_1 C_2 T_1/ C_1: C_N/ C_2: C_N/ "
	                          "T_1: T_A 0 1 0 C_1 C_2 A_1/ C_1: C_W 60/ C_2: C_N/ A_1: A_N/";
	CHECK(f.Do(child) == "op.4 failed at op.4.1: " + result.substr(13));
	// The task's own runtime condition: not the fault of the behaviour that it ends.
	CHECK(f.Do("T: T_A op.5 1 0 C_1 C_2 R_1 A_1/ C_1: C_T 99999999/ C_2: C_N/ R_1: R_C C_1/ C_1: C_F/ A_1: A_N/") ==
	      "op.5 failed: a condition that must hold all the time became false");
}

TEST_CASE("pause holds a behaviour, and resume and stop work on it") {
	Fixture f;
	f.Write("assets/a.mrsb", Entry("step", "C_W", {"A_RUN \"exec step\"", "A_W 0.02"}));
	f.Begin();
	f.Start(Task("op.1", "C_W 0.4"));
	REQUIRE(f.Until([&] { return f.Steps() >= 1; }));
	CHECK(f.Run("task pause").ok);
	for (int i = 0; i < 40; ++i) { // the command that was running may end
		f.agent->Tick();
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	const std::size_t steps = f.Steps();
	CHECK(f.Task().path == Lines{"op.1", "step"});
	auto &world = f.agent->Head().Controller().World();
	world.SetScalar("target.x", 7, 0); // as if it had been called for a position
	for (int i = 0; i < 40; ++i) {
		f.agent->Tick();
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	CHECK(f.Steps() == steps);
	CHECK(f.Run("task resume").ok);
	CHECK(world.Scalar("target.x", 0) == 7);
	REQUIRE(f.Until([&] { return f.Task().state == bb::TaskState::STOPPED; }));
	CHECK(f.Task().last_result == "op.1 succeeded");
	CHECK(f.Steps() > steps);

	f.Start(Task("op.2", "C_W 60"));
	REQUIRE(f.Until([&] { return f.Task().path == Lines{"op.2", "step"}; }));
	CHECK(f.Run("task stop").ok);
	CHECK_FALSE(f.agent->Head().Busy());
}

TEST_CASE("behaviours for other robots load, and the list says why BB cannot use them") {
	Fixture f;
	f.Write("assets/uav.mrsb",
	        Entry("flyto", "C_P3", {"A_FN A_PXY F_1 F_2/\nF_1: F_X layered_x 2 1 3/\nF_2: F_X layered_y 2 1 3"}) +
	            Entry("up", "C_H", {"A_W 1"}, 1, "C_H 3 1"));
	f.Begin();
	CHECK(f.List() == Lines{"assets/uav.mrsb", "  flyto  for C_P3  (not usable: no device does A_PXY)",
	                        "  up  for C_H  (not usable: it needs a value or role that BB does not have)"});
	CHECK(f.Do(Task("op.1", "C_P3 1 2 3 1 1 0 -1")) == "op.1 failed: BB cannot do it, for example because a device is missing");
}

TEST_CASE("a library from the assets folder opens no other files") {
	Fixture f;
	f.Write("secret.wav", "");
	const std::string play = "A_RUN \"play " + f.folder + "/secret.wav\"";
	f.Write("assets/a.mrsb", Entry("p", "C_W", {play}));
	f.Begin();
	const std::string result = f.Do(Task("op.1", "C_W 60"));
	INFO(result);
	CHECK(result.find("only files in BB's config, assets or photos folder") != std::string::npos);
}
