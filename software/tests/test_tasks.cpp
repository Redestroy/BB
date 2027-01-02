// The task commands and the task runner, on the MRS head node.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <thread>
#include <unistd.h>

#include "../agent/tasks/TaskRunner.h"
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace {
	using Lines = std::vector<std::string>;
	const std::string kConfig = std::string(BB_SOURCE_DIR) + "/config";
	const std::string kConditions = " 1 0 C_1 C_2 ";

	// A task that waits.
	std::string Wait(const std::string &id, const std::string &seconds) {
		return "T: T_A " + id + kConditions + "A_1..2/ C_1: C_N/ C_2: C_N/ A_1: A_W " + seconds + "/ A_2: A_N/ ";
	}
	// A task that ends at once: `end` is its end condition.
	std::string Check(const std::string &id, const std::string &end) {
		return "T: T_A " + id + kConditions + "A_1/ C_1: C_N/ C_2: " + end + "/ A_1: A_N/ ";
	}

	struct Fixture {
		bb::Agent agent;

		explicit Fixture(std::vector<std::unique_ptr<bb::Module>> modules = bb::MakeModules())
		    : agent(kConfig, std::move(modules)) {}

		const bb::TaskStatus &Task() { return agent.State().task; }

		bool Until(const std::function<bool()> &done) {
			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			while (!done()) {
				if (std::chrono::steady_clock::now() > end)
					return false;
				agent.Tick();
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
			}
			return true;
		}
		bool Finish() {
			return Until([&] { return Task().state == bb::TaskState::STOPPED; });
		}
		void Ticks(int n) {
			while (n--)
				agent.Tick();
		}

		// Every task command ends at once.
		bb::Result Run(const std::string &line, Lines *lines = nullptr) {
			std::optional<bb::Result> result;
			agent.Runner().Run(
			    line, bb::Source::CLI,
			    [&](const std::string &text) {
				    if (lines)
					    lines->push_back(text);
			    },
			    [&](const bb::Result &r) { result = r; });
			REQUIRE(result.has_value());
			return *result;
		}
		void Ok(const std::string &line) {
			const bb::Result result = Run(line);
			INFO(line, ": ", result.message);
			REQUIRE(result.ok);
		}
		Lines List() {
			Lines lines;
			CHECK(Run("task list", &lines).ok);
			return lines;
		}
	};

	struct TaskFile {
		std::string path = "/tmp/bb-test-XXXXXX";
		explicit TaskFile(const std::string &text) {
			close(mkstemp(path.data()));
			std::ofstream(path) << text;
		}
		~TaskFile() { std::remove(path.c_str()); }
	};
} // namespace

TEST_CASE("a set runs in file order, and the status follows it") {
	Fixture f;
	CHECK(f.Task().selection == "order");
	const TaskFile file("T: T_S op.7" + kConditions + "T_1 T_2/ C_1: C_N/ C_2: C_N/\n" + "T_1: T_A 0" + kConditions +
	                    "A_1..3/ C_1: C_N/ C_2: C_N/ A_1: A_W 0.1/ A_2: A_W 0.2/ A_3: A_N/\n" + "T_2: T_A 0" + kConditions +
	                    "A_1..2/ C_1: C_N/ C_2: C_N/ A_1: A_W 0.1/ A_2: A_N/\n" + Wait("op.2", "0.05"));
	CHECK(f.Run("task load " + file.path).message == "2 tasks loaded");
	CHECK(f.Task().set == file.path.substr(5));
	CHECK(f.Task().waiting == 2);
	CHECK(f.List() == Lines{"op.7  waiting", "  op.7.1  waiting", "  op.7.2  waiting", "op.2  waiting"});
	f.Ticks(3);
	CHECK(f.Task().state == bb::TaskState::STOPPED); // loading does not start it

	f.Ok("task start");
	REQUIRE(f.Until([&] { return f.Task().step == 1; }));
	CHECK(f.agent.State().state == bb::AgentState::BUSY);
	CHECK(f.Task().path == Lines{"op.7", "op.7.1"});
	CHECK(f.Task().action == "wait 0.1 s");
	CHECK(f.Task().steps == 2);
	CHECK(f.Task().waiting == 1);
	REQUIRE(f.Until([&] { return f.Task().step == 2; }));
	CHECK(f.Task().action == "wait 0.2 s");
	REQUIRE(f.Until([&] { return f.Task().path == Lines{"op.7", "op.7.2"}; }));
	CHECK(f.List() == Lines{"op.7  running", "  op.7.1  succeeded", "  op.7.2  running", "op.2  waiting"});
	REQUIRE(f.Until([&] { return f.Task().path == Lines{"op.2"}; }));
	CHECK(f.Task().last_result == "op.7 succeeded");
	REQUIRE(f.Finish());
	CHECK(f.Task().succeeded == 2);
	CHECK(f.Task().waiting == 0);
	CHECK(f.Task().path.empty());
	CHECK(f.Task().action.empty());
	CHECK(f.Task().last_result == "op.2 succeeded");
	CHECK(f.agent.State().state == bb::AgentState::IDLE);
	CHECK_FALSE(f.agent.Head().Busy());

	// Only what was added since; then everything again.
	f.Ok("task add '" + Check("op.3", "C_N") + "'");
	f.Ok("task start");
	CHECK(f.Task().waiting == 1);
	REQUIRE(f.Finish());
	CHECK(f.Task().succeeded == 3);
	f.Ok("task start");
	CHECK(f.Task().waiting == 3);
	REQUIRE(f.Finish());
	CHECK(f.Task().succeeded == 3);
}

TEST_CASE("pause holds the active task, and resume goes on with it") {
	Fixture f;
	// Unquoted, as someone would type it on BB's keyboard.
	f.Ok("task add T: T_A op.1 1 0 C_1 C_2 A_1..3/ C_1: C_N/ C_2: C_N/ A_1: A_W 0.01/ A_2: A_W 0.05/ A_3: A_N/");
	f.Ok("task add " + Wait("op.2", "0.01"));
	CHECK_FALSE(f.Run("task pause").ok);
	CHECK_FALSE(f.Run("task resume").ok);
	f.Ok("task start");
	REQUIRE(f.Until([&] { return f.Task().step == 2; }));
	f.Ok("task pause");
	CHECK_FALSE(f.Run("task pause").ok);
	CHECK_FALSE(f.Run("task start").ok);
	std::this_thread::sleep_for(std::chrono::milliseconds(60));
	f.Ticks(20);
	CHECK(f.agent.State().state == bb::AgentState::PAUSED);
	CHECK(f.agent.Head().Busy());
	CHECK(f.Task().path == Lines{"op.1"});
	CHECK(f.Task().step == 2);
	CHECK(f.Task().succeeded == 0);
	CHECK(f.List() == Lines{"op.1  paused", "op.2  waiting"});
	f.Ok("task resume");
	REQUIRE(f.Finish());
	CHECK(f.Task().succeeded == 2);
}

TEST_CASE("pause and stop work before the controller has taken the task") {
	Fixture f;
	f.Ok("task add " + Wait("op.1", "0.01"));
	f.Ok("task start");
	f.Ok("task pause"); // before anything was picked
	f.Ticks(5);
	CHECK(f.Task().waiting == 1);
	f.Ok("task resume");
	f.Ticks(1); // picked, not begun
	CHECK(f.Task().path == Lines{"op.1"});
	f.Ok("task pause");
	f.Ticks(5);
	CHECK(f.Task().path == Lines{"op.1"});
	f.Ok("task stop");
	CHECK_FALSE(f.agent.Head().Busy());
	f.Ok("task start");
	f.Ticks(1);
	f.Ok("task pause");
	f.Ticks(3);
	f.Ok("task resume");
	REQUIRE(f.Finish());
	CHECK(f.Task().succeeded == 1);
	CHECK_FALSE(f.agent.Head().Busy());
}

TEST_CASE("stop ends the active task, and start begins again") {
	Fixture f;
	CHECK_FALSE(f.Run("task stop").ok);
	CHECK_FALSE(f.Run("task start").ok); // nothing loaded
	f.Ok("task add " + Check("op.1", "C_N"));
	f.Ok("task add " + Wait("op.2", "60"));
	for (const bool paused : {false, true}) {
		f.Ok("task start");
		REQUIRE(f.Until([&] { return f.Task().step == 1; }));
		CHECK_FALSE(f.Run("task load tasks/demo.mrst").ok);
		if (paused)
			f.Ok("task pause");
		f.Ok("task stop");
		CHECK(f.Task().state == bb::TaskState::STOPPED);
		CHECK(f.Task().path.empty());
		CHECK(f.Task().last_result == "op.2 stopped");
		CHECK_FALSE(f.agent.Head().Busy());
		CHECK(f.List() == Lines{"op.1  succeeded", "op.2  waiting"});
		f.Ticks(3);
		CHECK(f.Task().state == bb::TaskState::STOPPED);
	}
	f.agent.Head().Rebuild(f.agent.Head().Definition()); // the tasks outlive the device tree
	f.Ok("task start");
	CHECK(f.Task().waiting == 2);
	REQUIRE(f.Until([&] { return f.Task().path == Lines{"op.2"}; }));
	CHECK(f.Task().succeeded == 1);
	f.Ok("task stop");
	f.Ok("task load tasks/demo.mrst");
	CHECK(f.Task().waiting == 3);
	CHECK(f.Task().last_result.empty());
}

TEST_CASE("a failed task says why, and the next one runs") {
	Fixture f;
	f.Ok("task add T: T_S op.1" + kConditions + "T_1 T_2/ C_1: C_N/ C_2: C_N/ T_1: T_A 0" + kConditions +
	     "A_1/ C_1: C_N/ C_2: C_F/ A_1: A_N/ T_2: T_A 0" + kConditions + "A_1/ C_1: C_N/ C_2: C_N/ A_1: A_N/");
	const auto run = [&](const std::string &task) {
		f.Ok("task add " + task);
		f.Ok("task start");
		REQUIRE(f.Finish());
		return f.Task().last_result;
	};
	f.Ok("task start");
	REQUIRE(f.Finish());
	CHECK(f.Task().last_result == "op.1 failed at op.1.1: its end condition is false");
	CHECK(f.List() ==
	      Lines{"op.1  failed: its end condition is false", "  op.1.1  failed: its end condition is false", "  op.1.2  skipped"});
	CHECK(run("T: T_A op.2" + kConditions + "A_1..2/ C_1: C_N/ C_2: C_N/ A_1: A_L 1 255/ A_2: A_N/") ==
	      "op.2 failed: BB cannot do it, for example because a device is missing");
	CHECK(run("T: T_A op.3" + kConditions + "A_1/ C_1: C_F/ C_2: C_N/ A_1: A_N/") ==
	      "op.3 failed: its start condition is false, and BB has no behaviour that makes it true");
	// Conditions on other tasks of the set.
	CHECK(run(Check("op.4", "C_S op.1.1 FAILED")) == "op.4 succeeded");
	CHECK(run(Check("op.5", "C_S op.4 FAILED")) == "op.5 failed: its end condition is false");
	CHECK(run(Check("op.6", "C_S op.99 DONE")) == "op.6 failed: it needs a value that BB does not know");
	CHECK(f.Task().failed == 5);
	CHECK(f.Task().succeeded == 1);
}

TEST_CASE("bad input changes nothing") {
	Fixture f;
	f.Ok("task add " + Wait("op.1", "1"));
	const TaskFile broken("# comment\n" + Wait("op.1", "1") + "\nT: T_A op.2 oops/\n");
	CHECK(f.Run("task load " + broken.path).message.rfind("line 3: ", 0) == 0);
	const TaskFile twice(Wait("op.1", "1") + Wait("op.1", "1"));
	CHECK(f.Run("task load " + twice.path).message == "the id op.1 is already used");
	const TaskFile empty("@: MRS 0.1/\n");
	CHECK(f.Run("task load " + empty.path).message == "there is no task in it");
	const TaskFile large(std::string(1024 * 1024 + 1, ' '));
	CHECK_FALSE(f.Run("task load " + large.path).ok);
	for (const std::string line : {"task load /no/such/file", "task load /dev/zero", "task load .", "task load", "task load a b",
	                               "task add", "task add hello", "task start now", "task list all", "task select x"}) {
		INFO(line);
		CHECK_FALSE(f.Run(line).ok);
	}
	CHECK(f.Run("task add " + Wait("0", "1")).message.find("needs an id") != std::string::npos);
	CHECK(f.Run("task add " + Wait("op.1", "1")).message == "the id op.1 is already used");
	CHECK(f.List() == Lines{"op.1  waiting"});
	CHECK(f.Task().set == "added tasks");
}

TEST_CASE("another selection algorithm can be added and chosen") {
	struct Last : bb::TaskSelector {
		bool *ready;
		explicit Last(bool *r) : ready(r) {}
		std::string Name() const override { return "last"; }
		std::string Help() const override { return "the last one first"; }
		std::optional<std::size_t> Select(const std::vector<const MRS::Task::Task *> &waiting,
		                                  const MRS::Environment::Worldview &, double) override {
			return *ready ? std::optional<std::size_t>(waiting.size() - 1) : std::nullopt;
		}
	};
	struct Host : bb::Module {
		bool ready = false;
		std::unique_ptr<bb::TaskReader> reader;
		std::unique_ptr<bb::TaskRunner> runner;
		void Setup(bb::Agent &agent) override {
			reader = std::make_unique<bb::TaskReader>(agent.StepCommands(), agent.Head().Functions());
			auto selectors = bb::MakeTaskSelectors();
			selectors.push_back(std::make_unique<Last>(&ready));
			runner = std::make_unique<bb::TaskRunner>(agent, std::move(selectors));
		}
		void OnHeadRebuilt(bb::Agent &) override { runner->OnHeadRebuilt(); }
		void Tick(bb::Agent &, double t) override { runner->Tick(t); }
	};
	auto *host = new Host;
	std::vector<std::unique_ptr<bb::Module>> modules;
	modules.emplace_back(host);
	modules.push_back(bb::MakeDeviceModule()); // these are for the device types in bb.mrsd
	modules.push_back(bb::MakeAudioModule());
	modules.push_back(bb::MakeCameraModule());
	Fixture f(std::move(modules));
	host->runner->Add(host->reader->FromText(Wait("op.1", "0.01") + Wait("op.2", "0.01"), "test"));
	host->runner->Select("last");
	CHECK(f.Task().selection == "last");
	host->runner->Start();
	f.Ticks(5);
	CHECK(f.Task().state == bb::TaskState::RUNNING); // nothing picked yet
	CHECK(f.Task().waiting == 2);
	host->ready = true;
	REQUIRE(f.Finish());
	CHECK(f.Task().last_result == "op.1 succeeded");
	CHECK(f.Task().succeeded == 2);
}
