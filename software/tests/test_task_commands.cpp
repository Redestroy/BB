// BB commands as steps of MRS tasks: A_RUN, with a configuration of its own.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <unistd.h>

#include "bb/Agent.h"
#include "bb/Modules.h"
#include "bb/Text.h"

namespace {
	namespace fs = std::filesystem;
	using Lines = std::vector<std::string>;

	// In every "@", the folder of the test. The programs write to the file `log` in it.
	const char *const kConfig = R"([player wav]
run = echo {file}
[program quick]
run = sh -c "echo quick >> log; echo one; echo two"
folder = @
[program slow]
run = sh slow.sh 30
folder = @
[program half]
run = sh slow.sh 0.3
folder = @
[program broken]
run = sh -c "echo oh no; sleep 0.2; exit 3"
[program chatty]
run = seq 1 5000
)";
	const char *const kSlow = "trap 'echo stopped >> log; kill $!; exit 1' TERM\n"
	                          "echo slow >> log\nsleep $1 &\nwait\necho ended >> log\n";

	struct Fixture {
		std::string folder;
		std::unique_ptr<bb::Agent> agent;

		Fixture() {
			char path[] = "/tmp/bb-task-commands-XXXXXX";
			REQUIRE(mkdtemp(path));
			folder = path;
			for (const char *file : {"bb.mrsd", "ports.txt"})
				fs::copy(std::string(BB_SOURCE_DIR) + "/config/" + file, folder);
			std::string config = kConfig;
			for (std::size_t at; (at = config.find('@')) != std::string::npos;)
				config.replace(at, 1, folder);
			Write("commands.conf", config);
			Write("slow.sh", kSlow);
			Write("beep.wav", "");
			// A computer with an HDMI display; see test_devices.cpp.
			fs::create_directories(folder + "/sys/class/drm/card0-HDMI-A-1");
			Write("sys/class/drm/card0-HDMI-A-1/status", "connected\n");
			setenv("BB_SCAN_ROOT", folder.c_str(), 1);
			agent = std::make_unique<bb::Agent>(folder, bb::MakeModules());
		}
		~Fixture() {
			agent.reset();
			fs::remove_all(folder);
		}

		void Write(const std::string &name, const std::string &text) { std::ofstream(folder + "/" + name) << text; }
		Lines Log() {
			std::ostringstream text;
			std::ifstream in(folder + "/log");
			if (in.peek() == std::ifstream::traits_type::eof())
				return {};
			text << in.rdbuf();
			return bb::CleanLines(text.str());
		}
		const bb::Status &State() { return agent->State(); }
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
		bool Finish() {
			return Until([&] { return Task().state == bb::TaskState::STOPPED; });
		}
		bool Logged(const Lines &lines) {
			return Until([&] { return Log() == lines; });
		}
		void Ticks(int n) {
			while (n--)
				agent->Tick();
		}

		bb::Result Run(const std::string &line) {
			std::optional<bb::Result> result;
			agent->Runner().Run(line, bb::Source::CLI, nullptr, [&](const bb::Result &r) { result = r; });
			REQUIRE(result.has_value());
			return *result;
		}
		void Ok(const std::string &line) {
			const bb::Result result = Run(line);
			INFO(line, ": ", result.message);
			CHECK(result.ok);
		}
		// As `bb run task add '...'` sends it.
		bb::Result Add(const std::string &task) { return Run("task add " + bb::JoinWords({task})); }
		void Start(const std::string &task) {
			const bb::Result added = Add(task);
			INFO(added.message);
			REQUIRE(added.ok);
			Ok("task start");
		}
	};

	// A task with these actions, and the end after them.
	std::string Steps(const std::string &id, const Lines &actions) {
		std::string refs, records;
		for (std::size_t i = 0; i < actions.size(); ++i)
			records += "A_" + std::to_string(i + 1) + ": " + actions[i] + "/\n";
		const std::string last = std::to_string(actions.size() + 1);
		return "T: T_A " + id + " 1 0 C_1 C_2 A_1.." + last + "/\nC_1: C_N/\nC_2: C_N/\n" + records + "A_" + last + ": A_N/\n";
	}
} // namespace

TEST_CASE("the steps of a task run one after the other, and the status shows them") {
	Fixture f;
	f.Start(Steps("op.1", {R"(A_RUN "show 'Hello / there\\nBB'")", R"(A_RUN "exec half")", R"(A_RUN "exec quick")",
	                       R"(A_RUN "show done")"}));
	REQUIRE(f.Until([&] { return f.Task().step == 2; }));
	CHECK(f.State().message == "Hello / there\nBB");
	CHECK(f.State().last_command.source == "task");
	CHECK(f.Task().action == "exec half");
	CHECK(f.Task().steps == 4);
	REQUIRE(f.Logged({"slow"}));
	CHECK(f.State().running == Lines{"exec half"});
	REQUIRE(f.Finish());
	CHECK(f.Log() == Lines{"slow", "ended", "quick"}); // each one once, and not before the one before it ended
	CHECK(f.State().task_output == Lines{"one", "two"});
	CHECK(f.Task().last_result == "op.1 succeeded");
	CHECK(f.State().running.empty());

	f.Start(Steps("op.2", {R"(A_RUN "exec chatty")"}));
	REQUIRE(f.Finish());
	CHECK(f.State().task_output.size() == 10);
	CHECK(f.State().task_output.back() == "5000");
}

TEST_CASE("the same command twice runs twice") {
	Fixture f;
	f.Start(Steps("op.1", {R"(A_RUN "exec quick")", R"(A_RUN "exec quick")"}));
	REQUIRE(f.Finish());
	CHECK(f.Log() == Lines{"quick", "quick"});
}

TEST_CASE("a command that fails makes the task fail with its message, and the next task runs") {
	Fixture f;
	f.Ok("task add " + bb::JoinWords({Steps("op.1", {R"(A_RUN "exec broken")", R"(A_RUN "exec quick")"})}));
	f.Ok("task add " + bb::JoinWords({Steps("op.2", {R"(A_RUN "exec missing")"})}));
	f.Start(Steps("op.3", {R"(A_RUN "show --on nowhere hi")"}));
	REQUIRE(f.Until([&] { return f.Task().failed == 1; }));
	CHECK(f.Task().last_result == "op.1 failed: sh failed with exit status 3");
	CHECK(f.State().task_output == Lines{"oh no"});
	REQUIRE(f.Until([&] { return f.Task().failed == 2; }));
	// What is not in the config cannot be run, as on the command line.
	CHECK(f.Task().last_result == "op.2 failed: no program 'missing' in commands.conf; 'exec' lists them");
	REQUIRE(f.Finish());
	CHECK(f.Task().last_result.rfind("op.3 failed: no display 'nowhere'", 0) == 0);
	CHECK(f.Log().empty());
	// The message belongs to that command only.
	f.Start(Steps("op.4", {"A_W 0.01"}));
	REQUIRE(f.Finish());
	CHECK(f.Task().last_result == "op.4 succeeded");
}

TEST_CASE("play in a task needs a speaker, as on the command line") {
	Fixture f;
	f.Start(Steps("op.1", {R"(A_RUN "play beep.wav")"}));
	REQUIRE(f.Finish());
	CHECK(f.Task().last_result.find("no speaker") != std::string::npos); // this computer has none
}

TEST_CASE("only the commands for tasks are taken, when the task is loaded") {
	Fixture f;
	const auto refused = [&](const std::string &action, const std::string &why) {
		const bb::Result result = f.Add(Steps("op.1", {action}));
		INFO(action, ": ", result.message);
		CHECK_FALSE(result.ok);
		CHECK(result.message.find(why) != std::string::npos);
	};
	for (const std::string line : {"task stop", "scan", "status", "help", "rm -rf /", "", "   ", "task"})
		refused("A_RUN \"" + line + "\"", "a task can use only these commands: api, emote, exec, investigate, look, photo, play, show, snap");
	refused(R"(A_RUN "show 'hi")", "missing closing '");
	refused("A_RUN 1", "needs a command in \"...\"");
	refused("A_RUN", "needs a command in \"...\"");
	refused("A_RUN show", "needs a command in \"...\"");
	const std::string start = "T: T_P op.1 1 0 C_1 C_2 A_1/ C_1: C_N/ C_2: C_N/ ";
	CHECK(f.Add(start + "A_1: A_MAP any A_1 commands A_2/ A_1: A_RUN \"show a\"/ A_2: A_RUN \"show b\"/").message.find("A_MAP") !=
	      std::string::npos);
	CHECK(f.Add(start + "A_1: A_FN A_RUN F_1/ F_1: F_K 1/").message.find("A_FN") != std::string::npos);
	CHECK(f.Run("task start").message == "no tasks are loaded");

	// And again when it runs, however the line got there.
	std::string message;
	f.agent->Runner().Run("task list", bb::Source::TASK, nullptr, [&](const bb::Result &r) { message = r.message; });
	CHECK(message == "a task cannot use 'task list'");
}

TEST_CASE("during a pause the command goes on and the next step waits") {
	Fixture f;
	f.Start(Steps("op.1", {R"(A_RUN "exec half")", R"(A_RUN "exec quick")"}));
	REQUIRE(f.Logged({"slow"}));
	f.Ok("task pause");
	REQUIRE(f.Logged({"slow", "ended"}));
	REQUIRE(f.Until([&] { return f.State().running.empty(); }));
	f.Ticks(20);
	CHECK(f.State().state == bb::AgentState::PAUSED);
	CHECK(f.Task().step == 1);
	CHECK(f.Log() == Lines{"slow", "ended"});
	f.Ok("task resume");
	REQUIRE(f.Finish());
	CHECK(f.Log() == Lines{"slow", "ended", "quick"}); // the first one did not run again
	CHECK(f.Task().last_result == "op.1 succeeded");
}

TEST_CASE("a command that fails during a pause is reported after it") {
	Fixture f;
	f.Start(Steps("op.1", {R"(A_RUN "exec broken")"}));
	REQUIRE(f.Until([&] { return !f.State().running.empty(); }));
	f.Ok("task pause");
	REQUIRE(f.Until([&] { return f.State().running.empty(); }));
	f.Ok("show other"); // another command in between does not change the reason
	f.Ok("task resume");
	REQUIRE(f.Finish());
	CHECK(f.Task().last_result == "op.1 failed: sh failed with exit status 3");
}

TEST_CASE("stop ends the command at once, also during a pause") {
	Fixture f;
	REQUIRE(f.Add(Steps("op.1", {R"(A_RUN "exec slow")", R"(A_RUN "exec quick")"})).ok);
	Lines log;
	for (const bool paused : {false, true}) {
		f.Ok("task start");
		log.push_back("slow");
		REQUIRE(f.Logged(log));
		if (paused)
			f.Ok("task pause");
		f.Ok("task stop");
		CHECK(f.State().running.empty()); // before the next tick
		log.push_back("stopped");
		REQUIRE(f.Logged(log));
		f.Ticks(5);
		CHECK(f.State().running.empty());
		CHECK(f.Task().last_result == "op.1 stopped");
	}
	// A start right after the stop runs the command again, and does not wait for the old one.
	f.Ok("task start");
	log.push_back("slow");
	REQUIRE(f.Logged(log));
	f.Ok("task stop");
	f.Ok("task start");
	REQUIRE(f.Until([&] { return f.Log().size() == log.size() + 2; }));
	CHECK(f.State().running == Lines{"exec slow"});
	f.Ok("task stop");
}

TEST_CASE("a task that ends in another way takes its command with it") {
	Fixture f;
	// Until 1 s has passed, or while a condition holds.
	f.Start("T: T_B op.1 1 0 C_1 C_2 C_3 T_1/ C_1: C_N/ C_2: C_N/ C_3: C_W 1/ "
	        "T_1: T_A 0 1 0 C_1 C_2 A_1..2/ C_1: C_N/ C_2: C_N/ A_1: A_RUN \"exec slow\"/ A_2: A_N/");
	REQUIRE(f.Logged({"slow"}));
	REQUIRE(f.Finish());
	CHECK(f.Task().last_result == "op.1 succeeded");
	CHECK(f.State().running.empty());
	REQUIRE(f.Logged({"slow", "stopped"}));
	f.Start("T: T_A op.2 1 0 C_1 C_2 R_1 A_1..2/ C_1: C_N/ C_2: C_N/ R_1: R_C C_1/ C_1: C_L 3 C_1/ C_1: C_W 1/ "
	        "A_1: A_RUN \"exec slow\"/ A_2: A_N/");
	REQUIRE(f.Finish());
	CHECK(f.Task().last_result == "op.2 failed: a condition that must hold all the time became false");
	CHECK(f.State().running.empty());
	REQUIRE(f.Logged({"slow", "stopped", "slow", "stopped"}));
}

TEST_CASE("a behaviour repeats its command, and the agent can end during one") {
	Fixture f;
	f.Start("T: T_B op.1 1 0 C_1 C_2 C_3 T_1/ C_1: C_N/ C_2: C_N/ C_3: C_F/ "
	        "T_1: T_A 0 1 0 C_1 C_2 A_1..2/ C_1: C_N/ C_2: C_N/ A_1: A_RUN \"exec quick\"/ A_2: A_N/");
	REQUIRE(f.Until([&] { return f.Log().size() >= 3; }));
	f.Ok("task stop");
	f.Start(Steps("op.2", {R"(A_RUN "exec slow")"}));
	f.Ok("task stop");
	f.Write("set.mrst", Steps("op.3", {R"(A_RUN "exec slow")"}));
	f.Ok("task load set.mrst");
	f.Ok("task start");
	REQUIRE(f.Until([&] { return f.Log().back() == "slow"; }));
	f.agent.reset();
	CHECK(f.Log().back() == "stopped");
	f.agent = std::make_unique<bb::Agent>(f.folder, bb::MakeModules());
}

TEST_CASE("the example in the config folder loads") {
	Fixture f;
	f.Ok("task load " BB_SOURCE_DIR "/config/tasks/commands.mrst");
}
