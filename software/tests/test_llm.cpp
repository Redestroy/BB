// `do` and `yes`, with a server in this process in place of a language model.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <httplib.h>
#include <mutex>
#include <nlohmann/json.hpp>
#include <sstream>
#include <thread>

#include "../agent/llm/LlmConfig.h"
#include "Interpret.h"
#include "bb/Agent.h"
#include "bb/Modules.h"
#include "bb/Text.h"

namespace {
	namespace fs = std::filesystem;
	using Json = nlohmann::ordered_json;
	using Lines = std::vector<std::string>;

	bool Contains(const std::string &text, const std::string &part) {
		return text.find(part) != std::string::npos;
	}

	// {"kind": "commands", ...} for commands such as {"show", "hello"}.
	std::string Commands(const std::vector<Lines> &commands) {
		Json list = Json::array();
		for (const Lines &command : commands)
			list.push_back({{"name", command[0]}, {"args", Lines(command.begin() + 1, command.end())}});
		return Json{{"kind", "commands"}, {"commands", list}}.dump();
	}
	std::string Kind(const std::string &kind) {
		return Json{{"kind", kind}, {"commands", Json::array()}}.dump();
	}

	// An OpenAI-style server that gives the same answer to everyone.
	class Model {
	  public:
		explicit Model(std::string answer = Kind("unclear"), std::string id = "tiny:1b") {
			Answer(std::move(answer));
			server_.Get("/v1/models", [this, id](const httplib::Request &, httplib::Response &response) {
				++checks;
				response.set_content(Json{{"object", "list"}, {"data", {{{"id", id}}}}}.dump(), "application/json");
			});
			server_.Post("/v1/chat/completions", [this](const httplib::Request &request, httplib::Response &response) {
				std::unique_lock<std::mutex> lock(mutex_);
				last_ = Json::parse(request.body);
				headers_ = request.headers;
				++requests;
				const int status = status_;
				const std::string answer = answer_;
				lock.unlock();
				for (int i = 0; wait && i < 500; ++i)
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				response.status = status;
				if (status != 200)
					response.set_content(Json{{"error", {{"message", "out of memory"}}}}.dump(), "application/json");
				else
					response.set_content(
					    Json{{"choices", {{{"message", {{"content", answer}}}, {"finish_reason", finish_reason}}}},
					         {"usage", {{"prompt_tokens", 400}, {"completion_tokens", 20}}}}
					        .dump(),
					    "application/json");
			});
			server_.Post("/v1/messages", [this](const httplib::Request &request, httplib::Response &response) {
				const std::lock_guard<std::mutex> lock(mutex_);
				last_ = Json::parse(request.body);
				headers_ = request.headers;
				++requests;
				response.set_content(
				    Json{{"content",
				          {{{"type", "thinking"}, {"thinking", ""}, {"signature", "x"}}, {{"type", "text"}, {"text", answer_}}}},
				         {"stop_reason", stop_reason},
				         {"usage", {{"input_tokens", 1000}, {"output_tokens", 200}}}}
				        .dump(),
				    "application/json");
			});
			const int port = server_.bind_to_any_port("127.0.0.1");
			REQUIRE(port > 0);
			url = "http://127.0.0.1:" + std::to_string(port) + "/v1";
			thread_ = std::thread([this] { server_.listen_after_bind(); });
			server_.wait_until_ready();
		}
		~Model() {
			wait = false;
			server_.stop();
			thread_.join();
		}
		void Answer(std::string answer, int status = 200) {
			const std::lock_guard<std::mutex> lock(mutex_);
			answer_ = std::move(answer);
			status_ = status;
		}
		Json Last() {
			const std::lock_guard<std::mutex> lock(mutex_);
			return last_;
		}
		std::string Header(const std::string &name) {
			const std::lock_guard<std::mutex> lock(mutex_);
			const auto header = headers_.find(name);
			return header == headers_.end() ? "" : header->second;
		}
		std::string System() { return Last()["messages"][0]["content"]; }

		std::string url;
		std::atomic<int> checks{0}, requests{0};
		std::atomic<bool> wait{false};
		std::string finish_reason = "stop";
		std::string stop_reason = "end_turn"; // of Claude's interface

	  private:
		httplib::Server server_;
		std::thread thread_;
		std::mutex mutex_;
		std::string answer_;
		int status_ = 200;
		httplib::Headers headers_;
		Json last_;
	};

	// Nothing listens there.
	const std::string kOff = "http://127.0.0.1:9/v1";

	std::string Backend(const std::string &name, const std::string &url, const std::string &more = "private = yes\n") {
		return "[backend " + name + "]\nurl = " + url + "\nmodel = tiny:1b\n" + more;
	}
	const std::string kLevels = "[commands]\nrun = show, emote, status, help, play, task start, exec\nask = tree, task load\n";

	struct Fixture {
		std::string folder;
		std::unique_ptr<bb::Agent> agent;
		Lines lines; // what the last command printed

		explicit Fixture(const std::string &config, const std::string &local = {}) {
			char path[] = "/tmp/bb-llm-XXXXXX";
			REQUIRE(mkdtemp(path));
			folder = path;
			for (const char *file : {"bb.mrsd", "ports.txt", "face.txt"})
				fs::copy(std::string(BB_SOURCE_DIR) + "/config/" + file, folder);
			File("commands.conf", "[player wav]\nrun = aplay {file}\n[program disk]\nrun = df\nhelp = free space\n"
			                      "[program slow]\nrun = sleep 20\n");
			File("llm.conf", config);
			if (!local.empty())
				File("llm.local.conf", local);
			File("tasks/demo.mrst", "");
			File("assets/sounds/bell.wav", "");
			File("sys/class/drm/card0-HDMI-A-1/status", "connected\n"); // see test_devices.cpp
			setenv("BB_SCAN_ROOT", folder.c_str(), 1);
			setenv("BB_ASSETS", (folder + "/assets").c_str(), 1);
			setenv("BB_STATE", (folder + "/state").c_str(), 1);
			setenv("BB_LLM", BB_BIN_DIR "/bb-llm", 1);
			setenv("HOME", "/nowhere", 1);
			agent = std::make_unique<bb::Agent>(folder, bb::MakeModules());
		}
		explicit Fixture(const Model &model) : Fixture(Backend("pc", model.url) + "[route command]\nuse = pc\n" + kLevels) {}
		~Fixture() {
			agent.reset();
			fs::remove_all(folder);
		}

		void File(const std::string &path, const std::string &text) {
			fs::create_directories(fs::path(folder + "/" + path).parent_path());
			std::ofstream(folder + "/" + path) << text;
		}
		bool Until(const std::function<bool()> &done) {
			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(15);
			while (!done()) {
				if (std::chrono::steady_clock::now() > end)
					return false;
				agent->Tick();
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
			}
			return true;
		}
		bb::Result Run(const std::string &line, bb::Source source = bb::Source::CLI) {
			lines.clear();
			std::optional<bb::Result> result;
			agent->Runner().Run(
			    line, source, [&](const std::string &text) { lines.push_back(text); }, [&](const bb::Result &r) { result = r; });
			REQUIRE(Until([&] { return result.has_value(); }));
			INFO(result->message);
			return *result;
		}
		std::string Error(const std::string &line, bb::Source source = bb::Source::CLI) {
			const bb::Result result = Run(line, source);
			CHECK_FALSE(result.ok);
			return result.message;
		}
		std::string Emote() const { return agent->State().face; }
	};
} // namespace

TEST_CASE("text becomes commands, which run in order") {
	Model model(Commands({{"emote", "serious"}, {"show", "it's", "a \"test\""}}));
	Fixture f(model);
	CHECK(f.Run("do look serious and show it").ok);
	CHECK(f.Emote() == "serious");
	CHECK(f.agent->State().last_command.line == "do look serious and show it");
	REQUIRE(f.lines.size() == 2);
	CHECK(f.lines[0] == "> emote serious");
	CHECK(bb::SplitWords(f.lines[1]) == Lines{">", "show", "it's", "a \"test\""});

	const Json sent = model.Last();
	CHECK(sent["model"] == "tiny:1b");
	CHECK(sent["messages"][1]["content"] == "look serious and show it");
	CHECK_FALSE(sent.contains("reasoning_effort"));
	CHECK(sent["response_format"]["json_schema"]["strict"] == true);
	const Json names =
	    sent["response_format"]["json_schema"]["schema"]["properties"]["commands"]["items"]["properties"]["name"]["enum"];
	CHECK(names.size() == 9);
	CHECK(std::find(names.begin(), names.end(), "do") == names.end());
	const std::string system = model.System();
	CHECK(Contains(system, "\nemote [FACE]: shows a face"));
	CHECK(Contains(system, ". FACE is one of: idle, "));
	CHECK(Contains(system, "\nplay FILE: plays an audio file. FILE is one of: assets/sounds/bell.wav\n"));
	CHECK(Contains(system, ". FILE is one of: tasks/demo.mrst\n"));
	CHECK(Contains(system, ". NAME is one of: disk (free space), slow\n"));
	CHECK(Contains(system, "\nshow [TEXT]: ")); // no choice with one display
}

TEST_CASE("a series stops at the first command that fails") {
	Model model(Commands({{"emote", "nobody"}, {"emote", "serious"}}));
	Fixture f(model);
	CHECK(Contains(f.Error("do x"), "emote nobody: no face 'nobody'"));
	CHECK(f.Emote().empty());
}

TEST_CASE("the text may have quotes in it") {
	Model model;
	Fixture f(model);
	f.Error("do what's the time, Anna's clock says \"nine\"", bb::Source::KEYBOARD);
	CHECK(model.Last()["messages"][1]["content"] == "what's the time, Anna's clock says \"nine\"");
	f.Error("do what's up", bb::Source::NETWORK);
	CHECK(model.Last()["messages"][1]["content"] == "what's up");
	f.Error(bb::JoinWords({"do", "it's \"me\""}));
	CHECK(model.Last()["messages"][1]["content"] == "it's \"me\"");
	CHECK(Contains(f.Error("do"), "usage: do [--model NAME] TEXT"));
	CHECK(Contains(f.Error("do " + std::string(3000, 'x')), "longer than 2000"));
	CHECK(model.requests == 3);
}

TEST_CASE("only the name of a command needs no model") {
	Model model;
	Fixture f(model);
	CHECK(f.Run("do Status.").ok);
	CHECK(f.lines.front() == "> status");
	CHECK(model.checks == 0);
	f.Error("do play"); // needs a file
	CHECK(model.requests == 1);
}

TEST_CASE("questions and unclear texts run nothing") {
	Model model(Kind("question"));
	Fixture f(model);
	CHECK(Contains(f.Error("do who invented the steam engine?"), "that is a question"));
	model.Answer(Kind("unclear"));
	CHECK(Contains(f.Error("do the thing"), "not sure what to do"));
}

TEST_CASE("some commands wait for a yes") {
	Model model(Commands({{"emote", "serious"}, {"task load", "tasks/none.mrst"}}));
	Fixture f(model);
	const auto ask = [&](bb::Source source = bb::Source::CLI) {
		const bb::Result result = f.Run("do load it", source);
		CHECK(result.ok);
		CHECK(Contains(result.message, "'yes' within 60 s"));
		CHECK(f.lines == Lines{"? emote serious", "? task load tasks/none.mrst"});
		CHECK(f.Emote().empty()); // not even the first one
	};
	SUBCASE("yes runs them all, once") {
		ask();
		CHECK(Contains(f.Error("yes"), "task load tasks/none.mrst: "));
		CHECK(f.Emote() == "serious");
		CHECK(f.Error("yes") == "nothing is waiting for a yes");
	}
	SUBCASE("another command in between withdraws them") {
		ask();
		f.Run("status");
		CHECK(Contains(f.Error("yes"), "nothing was run"));
		CHECK(f.Emote().empty());
	}
	SUBCASE("only the same side can say yes") {
		ask(bb::Source::KEYBOARD);
		CHECK(f.Error("yes", bb::Source::NETWORK) == "nothing is waiting for a yes");
		f.Error("yes", bb::Source::KEYBOARD);
		CHECK(f.Emote() == "serious");
	}
	SUBCASE("a new text replaces them") {
		ask();
		model.Answer(Kind("unclear"));
		f.Error("do never mind");
		CHECK(f.Error("yes") == "nothing is waiting for a yes");
	}
}

TEST_CASE("what came over the network stays limited to BB's folders") {
	Model model(Commands({{"play", "/etc/passwd"}}));
	Fixture f(model);
	std::optional<bb::Result> result;
	bb::Request request{"do play it", bb::Source::NETWORK};
	request.network = true;
	f.agent->Runner().Run(request, {}, [&](const bb::Result &r) { result = r; });
	REQUIRE(f.Until([&] { return result.has_value(); }));
	CHECK_FALSE(result->ok);
	CHECK(Contains(result->message, "folder"));

	result.reset();
	request.read_only = true;
	f.agent->Runner().Run(request, {}, [&](const bb::Result &r) { result = r; });
	CHECK(result->message == bb::kReadOnly);
}

TEST_CASE("a model that is off, or has no usable answer, is passed over") {
	Model second(Commands({{"emote", "serious"}}));
	const std::string rest = Backend("other", second.url, "price = 0 0\n") + "[route command]\nuse = pc, other\n" + kLevels;
	SUBCASE("off") {
		Fixture f(Backend("pc", kOff) + rest);
		CHECK(f.Run("do be serious").ok);
		CHECK(f.Emote() == "serious");
		// It is not private, so it needs no check.
		CHECK(second.checks == 0);
		return;
	}
	Model first;
	Fixture f(Backend("pc", first.url) + rest);
	SUBCASE("the server fails, for example because a game has the memory") {
		first.Answer("", 500);
	}
	SUBCASE("not JSON") {
		first.Answer("Sure! I will do that.");
	}
	SUBCASE("a command that BB does not have") {
		first.Answer(Commands({{"reboot"}}));
	}
	SUBCASE("a command that it may not use") {
		first.Answer(Commands({{"scan"}}));
	}
	SUBCASE("too many") {
		first.Answer(Commands({{"help"}, {"help"}, {"help"}, {"help"}, {"help"}, {"help"}}));
	}
	SUBCASE("none") {
		first.Answer(Commands({}));
	}
	CHECK(f.Run("do be serious").ok);
	CHECK(first.checks == 1);
	CHECK(f.Emote() == "serious");
}

TEST_CASE("without any model there is a reason") {
	Fixture off(Backend("pc", kOff) + "[route command]\nuse = pc\n" + kLevels);
	CHECK(off.Error("do x") == "no language model answered: pc: not reachable");

	Model model(Kind("unclear"), "another:2b");
	Fixture f(model);
	CHECK(f.Error("do x") == "no language model answered: pc: it does not have the model tiny:1b");
	CHECK(model.requests == 0);
}

TEST_CASE("the agent does not wait for a slow model") {
	Model model(Commands({{"emote", "serious"}}));
	model.wait = true;
	SUBCASE("cancelled") {
		Fixture f(model);
		std::optional<bb::Result> result;
		const auto id = f.agent->Runner().Run("do x", bb::Source::CLI, {}, [&](const bb::Result &r) { result = r; });
		REQUIRE(f.Until([&] { return model.requests == 1; }));
		CHECK(f.agent->State().running == Lines{"do x"});
		CHECK(f.agent->Runner().Cancel(id));
		CHECK(result->message == "cancelled");
	}
	SUBCASE("out of time") {
		Fixture f(Backend("pc", model.url, "private = yes\ntimeout = 1\n") + "[route command]\nuse = pc\n" + kLevels);
		CHECK(f.Error("do x") == "no language model answered: pc: no answer in time");
	}
}

TEST_CASE("cancelling `do` ends the command it runs") {
	Model model(Commands({{"exec", "slow"}}));
	Fixture f(model);
	const auto id = f.agent->Runner().Run("do x", bb::Source::CLI, {}, {});
	REQUIRE(f.Until([&] { return f.agent->State().running.size() == 2; }));
	CHECK(f.agent->Runner().Cancel(id));
	CHECK(f.agent->State().running.empty());
}

TEST_CASE("mistakes in the settings are named") {
	const std::string good = Backend("pc", kOff) + "[route command]\nuse = pc\n" + kLevels;
	const auto error = [](const std::string &config, const std::string &local = {}) {
		Fixture f(config, local);
		return f.Error("do x");
	};
	CHECK(Contains(error(good + "[backend b]\nurl = ftp://x\n"), "a url starts with http"));
	CHECK(Contains(error(good, "[backend pc]\ntimeout = 0\n"), "llm.local.conf line 2: timeout is"));
	CHECK(Contains(error(good, "[route command]\nuse = nobody\n"), "no [backend nobody]"));
	CHECK(Contains(error(good, "[commands]\nrun = fly\n"), "there is no command 'fly'"));
	CHECK(Contains(error(good, "[commands]\nrun = yes\n"), "can never use 'yes'"));
	CHECK(Contains(error(good, "[commands]\nrun = do\n"), "can never use 'do'"));
	CHECK(Contains(error("[backend pc]\nurl = " + kOff + "\n"), "needs a url and a model"));
}

TEST_CASE("the settings that BB comes with are right") {
	Fixture f("");
	fs::copy_file(std::string(BB_SOURCE_DIR) + "/config/llm.conf", f.folder + "/llm.conf", fs::copy_options::overwrite_existing);
	CHECK(f.Run("do status").ok);
}

TEST_CASE("local settings win, and thinking can be turned off") {
	Model model;
	Fixture f(Backend("pc", kOff) + "[route command]\nuse = pc\n" + kLevels,
	          "[backend pc]\nurl = " + model.url + "\neffort = none\n[commands]\nrun = show\n");
	f.Error("do x");
	CHECK(model.Last()["reasoning_effort"] == "none");
	CHECK_FALSE(Contains(model.System(), "emote"));
	CHECK(Contains(model.System(), "\ntree: ")); // the other level is as before
}

TEST_CASE("only a private backend learns the names of devices") {
	std::istringstream lines("text\tx\ncommand\tshow\t[--on DISPLAY] [TEXT]\tshows text\nprivate\tshow\tDISPLAY\tdesk\tdoor\n"
	                         "backend\ta\topenai\thttp://a\tm\t\t30\tcloud\t\t0\t0\n");
	const bb::llm::Request request = bb::llm::ReadRequest(lines);
	CHECK(Contains(bb::llm::MakePrompt(request, true).system,
	               "\nshow [--on DISPLAY] [TEXT]: shows text. DISPLAY is one of: desk, door\n"));
	const std::string system = bb::llm::MakePrompt(request, false).system;
	CHECK(Contains(system, "\nshow [TEXT]: shows text\n"));
	CHECK_FALSE(Contains(system, "door"));
	// Examples use only commands that are there.
	CHECK(Contains(system, "good luck"));
	CHECK_FALSE(Contains(system, "emote"));
}

TEST_CASE("the trial uses what BB tells the model") {
	const std::string folder = std::string(BB_SOURCE_DIR) + "/llm/trial/";
	std::ifstream request(folder + "request.txt"), prompt(folder + "prompt.json");
	std::ostringstream expected;
	expected << prompt.rdbuf();
	INFO("run in software/llm/trial: bb-llm --prompt < request.txt > prompt.json");
	CHECK(bb::llm::ShowPrompt(bb::llm::ReadRequest(request)) == expected.str());
}

TEST_CASE("a word from the usage is not an argument") {
	bb::llm::Request request;
	request.text = "what can you do";
	request.commands = {{"help", "[COMMAND]", ""}, {"show", "[--on DISPLAY] [TEXT]", ""}};
	const std::string answer = Commands({{"help", "COMMAND"}, {"show", "TEXT", "OK"}});
	CHECK(bb::llm::ReadAnswer(request, answer) == "kind\tcommands\nrun\thelp\nrun\tshow OK\n");
	request.text = "write TEXT on the display"; // it was said
	CHECK(Contains(bb::llm::ReadAnswer(request, answer), "run\tshow TEXT OK\n"));
}

namespace {
	// A paid backend. One request with the answer of Model costs 1000 * $1 + 200 * $5 for a million, so $0.002, with
	// Claude's interface; the most it can cost is more than $0.005.
	std::string Paid(const Model &model, const std::string &type, const std::string &key) {
		return "[backend paid]\ntype = " + type + "\nurl = " + model.url + "\nmodel = big\nprice = 1 5\nkey_file = " + key +
		       "\n[route command]\nuse = paid\n" + kLevels;
	}
	struct PaidFixture : Fixture {
		explicit PaidFixture(const Model &model, const std::string &type = "claude", const std::string &more = "") : Fixture("") {
			File("key", "x-api-key: hunter2\n");
			fs::permissions(folder + "/key", fs::perms(0600));
			File("llm.conf", Paid(model, type, folder + "/key") + more);
		}
		bb::llm::Usage Used() const { return bb::llm::ReadUsage(folder + "/state", std::time(nullptr))["paid"]; }
	};
} // namespace

TEST_CASE("Claude has an interface of its own") {
	Model model(Commands({{"emote", "serious"}}));
	PaidFixture f(model);
	f.File("llm.local.conf", "[backend paid]\neffort = low\n");
	CHECK(f.Run("do be serious").ok);
	CHECK(f.Emote() == "serious");
	CHECK(model.checks == 0);
	CHECK(model.Header("x-api-key") == "hunter2");
	CHECK(model.Header("anthropic-version") == "2026-10-21");
	const Json sent = model.Last();
	CHECK(sent["model"] == "big");
	CHECK(sent["messages"].size() == 1);
	CHECK(sent["output_config"]["effort"] == "low");
	CHECK(sent["output_config"]["format"]["type"] == "json_schema");
	CHECK(Contains(sent["system"], "robot BB"));
	CHECK_FALSE(sent.contains("temperature"));
	CHECK_FALSE(sent.contains("thinking"));
	f.File("llm.local.conf", "[backend paid]\neffort = none\n");
	CHECK(f.Run("do be serious").ok);
	CHECK(model.Last()["thinking"]["type"] == "disabled");
	CHECK_FALSE(model.Last()["output_config"].contains("effort"));
}

TEST_CASE("requests are logged with what they cost") {
	Model model(Commands({{"emote", "serious"}}));
	PaidFixture f(model);
	CHECK(f.Run("do be serious").ok);
	bb::llm::Usage used = f.Used();
	CHECK(used.day.requests == 1);
	CHECK(used.day.tokens_in == 1000);
	CHECK(used.day.tokens_out == 200);
	CHECK(used.day.cost == 2'000'000); // $0.002
	CHECK(used.month.cost == used.day.cost);

	model.stop_reason = "refusal"; // costs money too
	CHECK(Contains(f.Error("do be serious"), "paid: it declined to answer (refusal)"));
	CHECK(f.Used().day.cost == 4'000'000);

	CHECK(f.Run("llm usage").ok);
	CHECK(f.lines == Lines{"paid", "  today:      2 requests, 2000 tokens in, 400 out, $0.0040 of $0.25",
	                       "  this month: 2 requests, 2000 tokens in, 400 out, $0.0040 of $10.00"});

	// Neither the text nor the key is in the log, and only BB's user can read it.
	for (const auto &file : fs::directory_iterator(f.folder + "/state")) {
		std::ostringstream text;
		text << std::ifstream(file.path()).rdbuf();
		CHECK_FALSE(Contains(text.str(), "serious"));
		CHECK_FALSE(Contains(text.str(), "hunter2"));
		CHECK((fs::status(file).permissions() & fs::perms(0077)) == fs::perms::none);
	}
}

TEST_CASE("nothing is sent over a limit") {
	Model model(Commands({{"emote", "serious"}}));
	SUBCASE("a day") {
		PaidFixture f(model, "claude", "[limits]\nday = 0.012\n"); // $0.002 each, and room for the most one can cost
		int sent = 0;
		while (f.Run("do be serious").ok)
			REQUIRE(++sent < 9);
		CHECK(sent > 0);
		CHECK(model.requests == sent);
		CHECK(f.Used().day.cost <= 12'000'000);
		CHECK(Contains(f.Error("do be serious"), "paid: its limit of $0.012 a day is reached"));
	}
	SUBCASE("a month") {
		PaidFixture f(model, "claude", "[limits]\nmonth = 0.001\n");
		CHECK(Contains(f.Error("do be serious"), "its limit of $0.001 a month is reached"));
		CHECK(model.requests == 0);
	}
	SUBCASE("a minute") {
		PaidFixture f(model, "claude", "[limits]\nminute = 1\n");
		CHECK(f.Run("do be serious").ok);
		CHECK(Contains(f.Error("do be serious"), "its limit of 1 requests a minute is reached"));
		CHECK(model.requests == 1);
	}
	SUBCASE("the log cannot be written") {
		PaidFixture f(model);
		f.File("state", ""); // a file where the folder should be
		CHECK(Contains(f.Error("do be serious"), "cannot use the usage log"));
		CHECK(model.requests == 0);
	}
}

TEST_CASE("a request with an unknown cost counts in full, one that was refused does not") {
	Model model(Commands({{"emote", "serious"}}));
	SUBCASE("no answer in time") {
		model.wait = true;
		PaidFixture f(model, "openai");
		f.File("llm.local.conf", "[backend paid]\ntimeout = 1\n");
		CHECK(Contains(f.Error("do x"), "no answer in time"));
		CHECK(f.Used().day.cost > 5'000'000);
	}
	SUBCASE("refused") {
		model.Answer("", 401);
		PaidFixture f(model, "openai");
		CHECK(Contains(f.Error("do x"), "HTTP status 401"));
		CHECK(f.Used().day.requests == 1);
		CHECK(f.Used().day.cost == 0);
	}
	SUBCASE("no key") {
		PaidFixture f(model);
		fs::remove(f.folder + "/key");
		CHECK(Contains(f.Error("do x"), "cannot read the key file"));
		CHECK(f.Used().day.cost == 0);
		CHECK(model.requests == 0);
	}
}

TEST_CASE("a paid backend steps in when the model on the PC does not answer") {
	Model model(Commands({{"emote", "serious"}}));
	PaidFixture f(model);
	f.File("llm.local.conf", Backend("pc", kOff) + "[route command]\nuse = pc, paid\n");
	CHECK(f.Run("do be serious").ok);
	CHECK(f.lines == Lines{"pc: not reachable; used paid", "> emote serious"});
}

TEST_CASE("the log counts by day, month and minute") {
	char folder[] = "/tmp/bb-usage-XXXXXX";
	REQUIRE(mkdtemp(folder));
	std::tm noon{};
	noon.tm_year = 126, noon.tm_mon = 11, noon.tm_mday = 15, noon.tm_hour = 12, noon.tm_isdst = -1;
	const std::time_t now = std::mktime(&noon);
	const auto book = [&](std::time_t time) { bb::llm::Booking(folder, "a b", "m", 7, nullptr, time).Settle(3, 2, 5); };
	book(now - 45 * 24 * 3600); // another file
	book(now - 24 * 3600);
	book(now - 100);
	book(now - 10);
	std::ofstream(std::string(folder) + "/llm-usage-2026-12.txt", std::ios::app) << "1797 a_b m sta"; // power was lost here
	book(now);
	const auto used = bb::llm::ReadUsage(folder, now);
	REQUIRE(used.size() == 1);
	CHECK(used.at("a_b").month.requests == 4);
	CHECK(used.at("a_b").month.cost == 20);
	CHECK(used.at("a_b").day.requests == 3);
	CHECK(used.at("a_b").day.tokens_in == 9);
	CHECK(used.at("a_b").minute == 2);
	fs::remove_all(folder);
	CHECK(bb::llm::ReadUsage(folder, now).empty());
	CHECK(bb::llm::Price{0.10, 0.50}.Cost(1000, 200) == 200'000); // $0.0002
}

TEST_CASE("mistakes in the settings of paid backends are named") {
	const auto error = [](const std::string &settings) {
		Fixture f(Backend("a", "https://host/v1", settings) + "[route command]\nuse = a\n" + kLevels);
		return f.Error("do x");
	};
	CHECK(Contains(error(""), "needs a price"));
	CHECK(Contains(error("price = 1\n"), "price is two amounts"));
	CHECK(Contains(error("price = 1 -5\n"), "price is two amounts"));
	CHECK(Contains(error("price = 1 5\nkey_file = key\n"), "key_file starts with"));
	CHECK(Contains(error("price = 1 5\ntype = other\n"), "type is openai or claude"));
	CHECK(Contains(error("price = 1 5\n[limits]\nday = lots\n"), "expected an amount"));
	CHECK(Contains(error("price = 1 5\nkey_file = /key\nurl = http://host/v1\n"), "unencrypted"));
	CHECK(Contains(error("price = 1 5\n[commands]\nrun = llm usage\n"), "can never use 'llm usage'"));
}

TEST_CASE("ask answers in words and shows them") {
	Model model("The sky scatters\nblue\tlight.\n\n");
	Fixture f(model);
	const bb::Result result = f.Run("ask why's the sky blue?", bb::Source::KEYBOARD);
	CHECK(result.ok);
	CHECK(result.message == "answered by pc");
	CHECK(f.lines == Lines{"The sky scatters", "blue light."});
	CHECK(f.agent->State().message == "The sky scatters\nblue light.");
	const Json sent = model.Last();
	CHECK(sent["messages"][1]["content"] == "why's the sky blue?");
	CHECK(sent["max_tokens"] == 500);
	CHECK_FALSE(sent.contains("response_format"));
	CHECK_FALSE(Contains(model.System(), "emote")); // no commands

	model.finish_reason = "length"; // the start is better than nothing
	CHECK(f.Run("ask x").ok);
	CHECK(f.lines.back() == "blue light. ...");
	model.finish_reason = "stop";
	model.Answer("");
	CHECK(Contains(f.Error("ask x"), "pc: its answer was empty"));
	CHECK(Contains(f.Error("ask"), "usage: ask"));
	CHECK(Contains(f.Error("ask " + std::string(9000, 'x')), "longer than 8000"));
}

namespace {
	// The start of a JPEG file is enough: nothing here unpacks it, only its size is read.
	std::string SmallJpeg() {
		return std::string(
		    "\xFF\xD8\xFF\xC0\x00\x0B\x08\x00\x10\x00\x20\x01\x01\x11\x00\xFF\xDA\x00\x08\x01\x01\x00\x00\x3F\x00\xFF\xD9", 27);
	}
	const std::string kJpegBase64 = "/9j/wAALCAAQACABAREA/9oACAEBAAA/AP/Z";
} // namespace

TEST_CASE("a picture goes only to a private model, or the one that is named") {
	Model pc("A red ball."), cloud("A ball, I think.");
	Fixture f(Backend("pc", pc.url) + Backend("cloud", cloud.url, "price = 1 5\n") +
	          Backend("claude", cloud.url, "price = 1 5\ntype = claude\n") + "[route command]\nuse = cloud, pc\n" + kLevels);
	setenv("BB_PHOTOS", (f.folder + "/photos").c_str(), 1);
	f.agent = std::make_unique<bb::Agent>(f.folder, bb::MakeModules());
	unsetenv("BB_PHOTOS");
	f.File("photos/ball.jpg", SmallJpeg());

	CHECK(Contains(f.Error("look what's there?"), "no picture from virtual_camera yet"));
	REQUIRE(f.Run("see photos/ball.jpg").ok);
	bb::Result result = f.Run("look what's there?", bb::Source::KEYBOARD);
	CHECK(result.message == "answered by pc");
	CHECK(f.lines == Lines{"A red ball."});
	CHECK(f.agent->State().message == "A red ball.");
	CHECK(f.agent->State().looks == 1);
	Json content = pc.Last()["messages"][1]["content"];
	CHECK(content[0]["image_url"]["url"] == "data:image/jpeg;base64," + kJpegBase64);
	CHECK(content[1]["text"] == "what's there?");
	CHECK(f.Run("look --on virtual_camera is it red?").ok);
	CHECK(pc.Last()["messages"][1]["content"][1]["text"] == "is it red?");

	// Not even when the private one fails, or was not the first choice.
	pc.Answer("", 500);
	CHECK(Contains(f.Error("look what is it?"), "no language model answered: pc: "));
	REQUIRE(f.Run("llm use question cloud").ok);
	CHECK_FALSE(f.Run("look what is it?").ok);
	CHECK(cloud.requests == 0);

	result = f.Run("investigate --model cloud ball \"what is this?\"");
	CHECK(result.message == "answered by cloud");
	content = cloud.Last()["messages"][1]["content"];
	CHECK(content[0]["type"] == "image_url");
	CHECK(content[1]["text"] == "what is this?");
	CHECK(f.Run("investigate --model claude photos/ball.jpg").ok);
	content = cloud.Last()["messages"][0]["content"];
	CHECK(content[0]["source"] == Json{{"type", "base64"}, {"media_type", "image/jpeg"}, {"data", kJpegBase64}});
	CHECK(content[1]["text"] == "What is in this picture?");
	CHECK(f.Run("investigate --model cloud is it a ball").ok); // the newest picture of the camera
	CHECK(cloud.Last()["messages"][1]["content"][1]["text"] == "is it a ball");
	CHECK(cloud.requests == 3);
	CHECK(Contains(f.Error("investigate --model none"), "no language model 'none'"));
	CHECK(Contains(f.Error("investigate --model cloud", bb::Source::LLM), "may not choose"));
	CHECK(cloud.requests == 3);
}

TEST_CASE("without a private model, look answers no question") {
	Model cloud("x");
	Fixture f(Backend("cloud", cloud.url, "price = 1 5\n") + "[route command]\nuse = cloud\n" + kLevels);
	f.File("ball.jpg", SmallJpeg());
	REQUIRE(f.Run("see ball.jpg").ok);
	CHECK(Contains(f.Error("look what is it?"), "private = yes"));
	CHECK(cloud.requests == 0);
}

TEST_CASE("an answer is never run") {
	Model model(Commands({{"emote", "serious"}}));
	Fixture f(model);
	CHECK(f.Run("ask look serious").ok);
	CHECK(f.Emote().empty());
	CHECK(Contains(f.Error("yes"), "nothing is waiting"));
}

namespace {
	// Three models that say who they are.
	struct Routes {
		Model a{"I am a"}, b{"I am b"}, c{"I am c"};
		Fixture f{Backend("a", a.url) + Backend("b", b.url) + Backend("c", c.url) +
		          "[route command]\nuse = a\n[route question]\nuse = b\n[route complex]\nuse = c, b\n"
		          "[complex]\nwords = compare, step by step\n" +
		          kLevels};
		std::string Who(const std::string &line) {
			const bb::Result result = f.Run(line);
			CHECK(result.ok);
			return f.lines.back() + " / " + result.message;
		}
	};
	const std::string kComplex = "Compare a cat with a dog. Which is faster? Which is louder?";
} // namespace

TEST_CASE("a question goes to the model for its kind") {
	Routes r;
	CHECK(r.Who("ask who are you?") == "I am b / answered by b");
	CHECK(r.Who("ask " + kComplex) == "I am c / answered by c");
	CHECK(r.Who("ask --model a " + kComplex) == "I am a / answered by a");
	CHECK(r.a.Last()["messages"][1]["content"] == kComplex);
	CHECK(Contains(r.f.Error("ask --model nobody hi"), "no language model 'nobody'; there is a, b, c"));
	CHECK(Contains(r.f.Error("ask --model"), "--model needs"));
	CHECK(Contains(r.f.Error("ask --model a"), "usage: ask"));

	r.a.Answer(Commands({{"emote", "serious"}}));
	r.b.Answer(Commands({{"emote", "tired"}}));
	CHECK(r.f.Run("do be yourself").ok);
	CHECK(r.f.Emote() == "serious");
	CHECK(r.f.Run("do --model b be yourself").ok);
	CHECK(r.f.Emote() == "tired");
}

TEST_CASE("--model asks no other model") {
	Model model("hello");
	Fixture f(Backend("pc", kOff) + Backend("other", model.url) + "[route command]\nuse = pc, other\n" + kLevels);
	CHECK(f.Error("ask --model pc hi") == "no language model answered: pc: not reachable");
	CHECK(f.Run("ask hi").ok);
	CHECK(f.lines == Lines{"pc: not reachable", "hello"});
}

TEST_CASE("llm use picks a model until it is changed back") {
	Routes r;
	CHECK(r.f.Run("llm use question a").ok);
	CHECK(r.Who("ask hi") == "I am a / answered by a");
	CHECK(r.Who("ask " + kComplex) == "I am a / answered by a");
	r.f.agent.reset(); // also after a restart
	r.f.agent = std::make_unique<bb::Agent>(r.f.folder, bb::MakeModules());
	CHECK(r.Who("ask hi") == "I am a / answered by a");
	CHECK(r.f.Run("llm use").message == "there is a, b, c");
	CHECK(r.f.lines == Lines{"command:   a", "complex:   c, then b", "question:  a, then b  (picked with 'llm use')"});
	CHECK(r.f.Run("llm use question default").ok);
	CHECK(r.Who("ask hi") == "I am b / answered by b");
	CHECK(Contains(r.f.Error("llm use question nobody"), "no language model 'nobody'"));
	CHECK(Contains(r.f.Error("llm use sometimes a"), "usage: llm use"));
}

TEST_CASE("signs of a complex question") {
	bb::Complexity c;
	c.words = {"plan", "step by step"};
	CHECK(c.Score("Why is the sky blue?") == 0);
	CHECK(c.Score("What is version 3.5?") == 0);
	CHECK(c.Score("Water my plant") == 0);
	CHECK(c.Score("Make a plan!") == 1);
	CHECK(c.Score("Tell me step-by-step.") == 1);
	CHECK(c.Score("One. Two? Three") == 1);
	CHECK(c.Score(std::string(401, 'x')) == 1);
	CHECK(c.Score(std::string(1501, 'x')) == 2);
	CHECK(c.Score("What does if (a == b) do") == 1);
	CHECK(c.Score("Sort these: 1) milk 2) bread") == 1);
	CHECK(c.Score("It is hot - too hot") == 0);
	c.always = {"how do i"};
	CHECK(c.Score("How do I fix it?") == c.points);
	CHECK(c.Score("How does it work?") == 0);
}
