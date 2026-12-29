// The agent in this process: commands, jobs, programs and the MRS head node.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <thread>
#include <unistd.h>

#include "bb/Agent.h"
#include "bb/Client.h"
#include "bb/Modules.h"
#include "bb/Process.h"
#include "bb/SocketServer.h"

namespace {
	using Lines = std::vector<std::string>;
	const std::string kConfig = std::string(BB_SOURCE_DIR) + "/config";

	// A module made from functions, to try the agent out.
	struct TestModule : bb::Module {
		std::function<void(bb::Agent &)> setup;
		std::function<void()> tick;
		int rebuilt = 0;
		void Setup(bb::Agent &agent) override {
			if (setup)
				setup(agent);
		}
		void OnHeadRebuilt(bb::Agent &) override { ++rebuilt; }
		void Tick(bb::Agent &, double) override {
			if (tick)
				tick();
		}
	};

	struct Fixture {
		TestModule *module = new TestModule;
		std::unique_ptr<bb::Agent> agent;

		explicit Fixture(std::function<void(bb::Agent &)> setup = {}) {
			setenv("BB_SCAN_ROOT", "/nowhere", 1); // not what is connected to the computer that runs the test
			module->setup = std::move(setup);
			auto modules = bb::MakeModules();
			modules.emplace_back(module);
			agent = std::make_unique<bb::Agent>(kConfig, std::move(modules));
		}

		// Ticks until `done` holds; false after five seconds.
		bool Until(const std::function<bool()> &done) {
			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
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
			REQUIRE(Until([&] { return result.has_value(); }));
			return *result;
		}
	};

	void AddProgram(bb::Agent &agent, const std::string &name, bb::ProcessSpec spec) {
		agent.Commands().Add({name, "", "", [spec](const bb::Call &) -> bb::Outcome { return bb::StartProcess(spec); }});
	}

	bool Alive(int pid) {
		return kill(pid, 0) == 0;
	}
} // namespace

TEST_CASE("commands are found by their longest name") {
	bb::CommandRegistry commands;
	const auto run = [](const bb::Call &) -> bb::Outcome { return bb::Result::Ok(); };
	commands.Add({"task", "", "", run});
	commands.Add({"task load", "FILE", "", run});
	Lines args;
	CHECK(commands.Find({"task", "load", "x"}, args)->name == "task load");
	CHECK(args == Lines{"x"});
	CHECK(commands.Find({"task", "x"}, args)->name == "task");
	CHECK(args == Lines{"x"});
	CHECK(commands.Find({"load"}, args) == nullptr);
	CHECK(commands.Find({}, args) == nullptr);
	CHECK_THROWS_AS(commands.Add({"task", "", "", run}), std::logic_error);
	CHECK_THROWS_AS(commands.Add({"two  spaces", "", "", run}), std::logic_error);
	CHECK_THROWS_AS(commands.Add({"", "", "", run}), std::logic_error);
}

TEST_CASE("help and status answer, and are not the last command") {
	Fixture f;
	Lines lines;
	CHECK(f.Run("help", &lines).ok);
	CHECK(lines.size() == f.agent->Commands().All().size());
	lines.clear();
	CHECK(f.Run("help status", &lines).ok);
	CHECK(lines.size() == 2); // and `status raw`
	CHECK_FALSE(f.Run("help nothing").ok);
	lines.clear();
	CHECK(f.Run("status raw", &lines).ok);
	CHECK(bb::ReadStatus(lines).version == BB_VERSION);
	CHECK(f.agent->State().activity.line == "help nothing"); // not the display's own questions
	const int count = f.agent->State().activity.count;
	CHECK(f.Run("status").ok);
	CHECK(f.agent->State().activity.count == count + 1);
	CHECK(f.agent->State().last_command.line.empty());
	CHECK_FALSE(f.Run("dance").ok);
	CHECK(f.agent->State().activity.count == count + 1);
}

TEST_CASE("bad lines end as errors") {
	Fixture f([](bb::Agent &agent) {
		agent.Commands().Add({"throw", "", "", [](const bb::Call &) -> bb::Outcome { throw std::runtime_error("broken\n!"); }});
	});
	CHECK_FALSE(f.Run("").ok);
	CHECK_FALSE(f.Run("say \"hi").ok);
	CHECK(f.Run("dance").message == "unknown command 'dance'; 'help' lists the commands");
	CHECK(f.Run("throw").message == "broken !");
	CHECK(f.agent->State().last_command.line == "throw");
	CHECK_FALSE(f.agent->State().last_command.ok);
}

TEST_CASE("programs run as jobs") {
	Fixture f([](bb::Agent &agent) {
		AddProgram(agent, "talk", {{"sh", "-c", "echo out; echo err >&2; pwd; printf end"}, "/"});
		AddProgram(agent, "fail", {{"sh", "-c", "exit 3"}});
		AddProgram(agent, "die", {{"sh", "-c", "kill -9 $$"}});
		AddProgram(agent, "missing", {{"/no/such/program"}});
		AddProgram(agent, "slow", {{"sleep", "60"}, "", 0.1});
		AddProgram(agent, "much", {{"sh", "-c", "yes | head -n 20000"}});
		AddProgram(agent, "background", {{"sh", "-c", "sleep 60 & echo $!"}});
	});
	Lines lines;
	CHECK(f.Run("talk", &lines).ok);
	CHECK(lines == Lines{"out", "err", "/", "end"});
	CHECK(f.Run("fail").message == "sh failed with exit status 3");
	CHECK(f.Run("die").message == "sh was ended by signal 9");
	CHECK(f.Run("missing").message == "cannot start /no/such/program: No such file or directory");
	CHECK(f.Run("slow").message == "sleep took too long and was stopped");
	lines.clear();
	CHECK(f.Run("much", &lines).ok);
	CHECK(lines.size() == 20000);
	lines.clear();
	CHECK(f.Run("background", &lines).ok); // does not wait for what the program left behind
	REQUIRE(lines.size() == 1);
	kill(std::stoi(lines[0]), SIGKILL);
}

TEST_CASE("cancelling stops a program and its children") {
	Fixture f([](bb::Agent &agent) {
		AddProgram(agent, "family", {{"sh", "-c", "sleep 60 & echo $!; wait"}});
		AddProgram(agent, "stubborn", {{"sh", "-c", "trap '' TERM; echo $$; while :; do sleep 0.1; done"}});
	});
	for (const std::string command : {"family", "stubborn"}) {
		CAPTURE(command);
		int pid = 0;
		std::string end;
		const auto id = f.agent->Runner().Run(
		    command, bb::Source::CLI, [&](const std::string &line) { pid = std::stoi(line); },
		    [&](const bb::Result &r) { end = r.message; });
		REQUIRE(f.Until([&] { return pid != 0; }));
		CHECK(f.agent->State().running == Lines{command});
		CHECK(f.agent->State().state == bb::AgentState::BUSY);
		CHECK(f.agent->Runner().Cancel(id));
		CHECK(end == "cancelled");
		CHECK_FALSE(f.agent->Runner().Cancel(id));
		CHECK(f.agent->State().running.empty());
		CHECK(f.Until([&] { return !Alive(pid); }));
	}
}

TEST_CASE("a client that leaves cancels its command, and others go on") {
	Fixture f([](bb::Agent &agent) { AddProgram(agent, "slow", {{"sh", "-c", "echo $$; sleep 60"}}); });
	const std::string folder = "/tmp/bb-test-" + std::to_string(getpid());
	{
		bb::SocketServer server(folder + "/agent.sock", f.agent->Runner());
		auto client = std::make_unique<bb::Client>(bb::Source::CLI, folder + "/agent.sock");
		bb::Client other(bb::Source::KEYBOARD, folder + "/agent.sock");
		int pid = 0;
		client->Start("slow");
		REQUIRE(f.Until([&] {
			server.Poll(1);
			return client->Poll([&](const std::string &line) { pid = std::stoi(line); }) || pid;
		}));
		other.Start("help");
		CHECK(f.Until([&] {
			server.Poll(1);
			return other.Poll({}).has_value();
		}));
		CHECK(Alive(pid));
		client.reset();
		CHECK(f.Until([&] {
			server.Poll(1);
			return !Alive(pid);
		}));
		CHECK(f.agent->State().last_command.message == "cancelled");
	}
	unlink((folder + "/agent.sock.lock").c_str());
	rmdir(folder.c_str());
}

TEST_CASE("a job can end, start and cancel commands") {
	Fixture f;
	struct Suicide : bb::Job {
		bb::Agent &agent;
		const std::uint64_t &id;
		Suicide(bb::Agent &a, const std::uint64_t &i) : agent(a), id(i) {}
		std::optional<bb::Result> Poll(const bb::Print &print) override {
			agent.Runner().Cancel(id);
			print("still here");
			return bb::Result::Ok();
		}
	};
	std::uint64_t id = 0;
	int ends = 0;
	f.agent->Commands().Add({"suicide", "", "",
	                         [&](const bb::Call &) -> bb::Outcome { return std::make_unique<Suicide>(*f.agent, id); }, false,
	                         true});
	id = f.agent->Runner().Run("suicide", bb::Source::TASK, {}, [&](const bb::Result &r) {
		++ends;
		CHECK(r.message == "cancelled");
		f.agent->Runner().Run("help", bb::Source::TASK, {}, {});
	});
	f.agent->Tick();
	f.agent->Tick();
	CHECK(ends == 1);
	CHECK(f.agent->State().last_command.source == "task");
}

TEST_CASE("a failing module is reported and does not end the agent") {
	Fixture f;
	f.module->tick = [] { throw std::runtime_error("oops"); };
	f.agent->Tick();
	CHECK(f.agent->State().fault == "oops");
	f.module->tick = nullptr;
	f.agent->Tick();
	CHECK(f.agent->State().fault.empty());
}

TEST_CASE("the head node runs an MRS task without a robot body") {
	Fixture f;
	bb::HeadNode &head = f.agent->Head();
	CHECK(head.Robot().tree.Head().Name() == "bb");
	CHECK_FALSE(head.Busy());
	head.Controller().AddTasks("T: T_A op.1 1 0 C_1 C_2 A_1 A_2/ C_1: C_N/ C_2: C_N/ A_1: A_W 0.1/ A_2: A_N/");
	CHECK(head.Busy());
	CHECK_THROWS_AS(head.Rebuild(head.Definition()), std::logic_error);
	CHECK(f.Until([&] { return !head.Busy(); }));
	CHECK(head.Controller().StateOf("op.1") == MRS::Task::TaskState::SUCCEEDED);
}

TEST_CASE("the device tree can be rebuilt, and a bad definition changes nothing") {
	Fixture f;
	bb::HeadNode &head = f.agent->Head();
	const int before = f.module->rebuilt;
	CHECK(before > 0);
	const std::string bigger = "@: MRS 0.1/\nD: D_H bb head.default 2 robot_type bb id 1 D_1/\nD_1: D_X jetson group.default 0/";
	head.Rebuild(bigger);
	CHECK(f.module->rebuilt == before + 1);
	CHECK(head.Robot().tree.Nodes().size() == 2);
	CHECK_THROWS_AS(head.Rebuild("@: MRS 0.1/\nD: D_H bb no.such 1 id 1/"), MRS::BuildError);
	CHECK(f.module->rebuilt == before + 2);
	CHECK(head.Definition() == bigger);
	CHECK(head.Robot().tree.Nodes().size() == 2);
	f.agent->Tick();
	CHECK(f.agent->State().fault.empty());
}

TEST_CASE("modules can add ports and devices of their own") {
	struct Scanner : MRS::Port::IPortProvider {
		std::vector<MRS::Port::PortInfo> Scan() override { return {{*MRS::Port::PortType::FromName("USB"), "1-2"}}; }
		std::unique_ptr<MRS::Port::Port> Open(const MRS::Port::PortAssignment &a) override {
			return a.address == "1-2" ? std::make_unique<MRS::Port::Port>(a) : nullptr;
		}
		std::vector<MRS::Port::PortType> PortTypes() const override { return {*MRS::Port::PortType::FromName("USB")}; }
	};
	Fixture f([](bb::Agent &agent) { agent.Head().Platform().AddProvider(std::make_unique<Scanner>()); });
	auto &platform = f.agent->Head().Platform();
	const auto ports = platform.Scan();
	REQUIRE(ports.size() == 1);
	CHECK(platform.Offers(ports[0].type));
	CHECK(platform.Offers(MRS::Port::PortType::UART));
	MRS::Port::PortAssignment assignment;
	assignment.type = ports[0].type;
	assignment.address = "1-2";
	CHECK(platform.Open(assignment) != nullptr);
	assignment.address = "9-9";
	CHECK(platform.Open(assignment) == nullptr);
}

TEST_CASE("paths start at the config folder") {
	Fixture f;
	CHECK(f.agent->Path("/a/b") == "/a/b");
	CHECK(f.agent->Path("tasks/x") == kConfig + "/tasks/x");
	CHECK_THROWS_AS(f.agent->ReadFile("nothing"), std::runtime_error);
	CHECK_THROWS_AS(f.agent->ReadFile("."), std::runtime_error);
}
