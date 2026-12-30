// From a cue to a command: listen with the virtual microphone, and a server in this process in place of the services.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <httplib.h>
#include <mutex>
#include <nlohmann/json.hpp>
#include <thread>
#include <unistd.h>

#include "Usage.h"
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace {
	namespace fs = std::filesystem;
	using Json = nlohmann::json;
	using Lines = std::vector<std::string>;
	constexpr int kRate = 16000;

	bool Contains(const std::string &text, const std::string &part) {
		return text.find(part) != std::string::npos;
	}

	std::string Number(std::uint32_t number, int count) {
		std::string bytes;
		for (int i = 0; i < count; ++i)
			bytes += static_cast<char>(number >> (8 * i) & 0xFF);
		return bytes;
	}

	// A wav file with tones, which BB takes for speech, of these lengths, and `pause` seconds around each.
	std::string Speech(const std::vector<double> &tones, double pause = 0.6) {
		std::string data;
		const auto add = [&data](double seconds, double loudness) {
			for (int i = 0; i < static_cast<int>(seconds * kRate); ++i)
				data += Number(static_cast<std::uint16_t>(static_cast<std::int16_t>(loudness * std::sin(0.3 * i))), 2);
		};
		add(pause, 10);
		for (const double tone : tones) {
			add(tone, 5000);
			add(pause, 10);
		}
		const auto size = static_cast<std::uint32_t>(data.size());
		return "RIFF" + Number(size + 36, 4) + "WAVEfmt " + Number(16, 4) + Number(1, 2) + Number(1, 2) + Number(kRate, 4) +
		       Number(kRate * 2, 4) + Number(2, 2) + Number(16, 2) + "data" + Number(size, 4) + data;
	}

	std::string Decode(const std::string &base64) {
		const std::string digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string data;
		unsigned bits = 0;
		int count = 0;
		for (const char c : base64) {
			if (c == '=')
				break;
			bits = bits << 6 | static_cast<unsigned>(digits.find(c));
			if ((count += 6) >= 8)
				data += static_cast<char>(bits >> (count -= 8) & 0xFF);
		}
		return data;
	}

	// A speech service that hears the texts in `says`, one after another, and a language model that always answers `model`.
	class Server {
	  public:
		explicit Server(Lines says) : says_(std::move(says)) {
			server_.Get("/v1/models", [](const httplib::Request &, httplib::Response &response) {
				response.set_content(R"({"data": [{"id": "ears"}, {"id": "tiny"}]})", "application/json");
			});
			server_.Post("/v1/audio/transcriptions", [this](const httplib::Request &request, httplib::Response &response) {
				const std::lock_guard<std::mutex> lock(mutex_);
				last_ = Json::parse(request.body);
				key_ = request.get_header_value("Authorization");
				const auto n = static_cast<std::size_t>(heard++);
				Json answer = {{"text", n < says_.size() ? says_[n] : ""}};
				if (cost > 0)
					answer["usage"]["cost"] = cost.load();
				response.set_content(answer.dump(), "application/json");
			});
			server_.Post("/v1/chat/completions", [this](const httplib::Request &request, httplib::Response &response) {
				const std::lock_guard<std::mutex> lock(mutex_);
				const Json body = Json::parse(request.body);
				texts_.push_back(body["messages"][1]["content"]);
				const std::string answer = body.contains("response_format") ? model : "Because of the air.";
				response.set_content(Json{{"choices", {{{"message", {{"content", answer}}}, {"finish_reason", "stop"}}}}}.dump(),
				                     "application/json");
			});
			const int port = server_.bind_to_any_port("127.0.0.1");
			REQUIRE(port > 0);
			url = "http://127.0.0.1:" + std::to_string(port) + "/v1";
			thread_ = std::thread([this] { server_.listen_after_bind(); });
			server_.wait_until_ready();
		}
		~Server() {
			server_.stop();
			thread_.join();
		}
		Json Last() {
			const std::lock_guard<std::mutex> lock(mutex_);
			return last_;
		}
		std::string Key() {
			const std::lock_guard<std::mutex> lock(mutex_);
			return key_;
		}
		Lines Texts() { // that the language model got
			const std::lock_guard<std::mutex> lock(mutex_);
			return texts_;
		}
		// Of the last sound.
		double Seconds() { return static_cast<double>(Decode(Last()["input_audio"]["data"]).size() - 44) / 2 / kRate; }

		std::string url, model = R"({"kind": "unclear", "commands": []})";
		std::atomic<int> heard{0};
		std::atomic<double> cost{0};

	  private:
		httplib::Server server_;
		std::thread thread_;
		std::mutex mutex_;
		Lines says_, texts_;
		Json last_;
		std::string key_;
	};

	const std::string kOff = "http://127.0.0.1:9/v1"; // nothing listens there

	struct Fixture {
		std::string folder;
		std::unique_ptr<bb::Agent> agent;
		Lines lines;

		explicit Fixture(const Server &server, const std::string &listen = "use = pc\n", const std::string &pc = {}) {
			char path[] = "/tmp/bb-voice-XXXXXX";
			REQUIRE(mkdtemp(path));
			folder = path;
			for (const char *file : {"bb.mrsd", "ports.txt", "face.txt"})
				fs::copy(std::string(BB_SOURCE_DIR) + "/config/" + file, folder);
			File("audio.conf", "[speech]\nsilence = 0.3\n");
			File("commands.conf", "[program slow]\nrun = sleep 20\n[player wav]\nrun = sh -c 'sleep 20' {file}\n");
			File("key", "Authorization: Bearer secret\n");
			fs::permissions(folder + "/key", fs::perms::owner_read);
			File("proc/asound/card0/eld#0.3", "sad_count 1\n"); // the display has a speaker
			File("proc/asound/card0/pcm3p/info", "");
			File("voice.conf", "[service pc]\nurl = " + (pc.empty() ? server.url : pc) +
			                       "\nmodel = ears\nprivate = yes\n[service cloud]\nurl = " + server.url +
			                       "\nmodel = ears\nprice = 3.6\nkey_file = " + folder + "/key\n[listen]\nwait = 1\n" + listen);
			File("llm.conf", "[backend local]\nurl = " + server.url +
			                     "\nmodel = tiny\nprivate = yes\n[route command]\nuse = local\n[limits]\nday = 0.025\n"
			                     "[commands]\nrun = show, emote, task start, exec, play\nask = tree\n");
			File("tasks/wait.mrst", "@: MRS 0.1/\nT: T_A nap.1 1 0 C_1 C_2 A_1/ C_1: C_N/ C_2: C_N/ A_1: A_W 60/\n");
			File("say.wav", Speech({0.5}));
			File("sys/class/drm/card0-HDMI-A-1/status", "connected\n"); // see test_devices.cpp
			setenv("BB_SCAN_ROOT", folder.c_str(), 1);
			setenv("BB_STATE", (folder + "/state").c_str(), 1);
			setenv("BB_LLM", BB_BIN_DIR "/bb-llm", 1);
			agent = std::make_unique<bb::Agent>(folder, bb::MakeModules());
		}
		~Fixture() {
			agent.reset();
			fs::remove_all(folder);
		}
		void File(const std::string &path, const std::string &text) const {
			fs::create_directories(fs::path(folder + "/" + path).parent_path());
			std::ofstream(folder + "/" + path, std::ios::binary) << text;
		}
		bool Until(const std::function<bool()> &done, double seconds = 10) {
			const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
			while (!done()) {
				if (std::chrono::steady_clock::now() > end)
					return false;
				agent->Tick();
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			return true;
		}
		bb::Result Run(const std::string &line, bb::Source source = bb::Source::CLI) {
			std::optional<bb::Result> result;
			lines.clear();
			agent->Runner().Run(
			    line, source, [this](const std::string &text) { lines.push_back(text); },
			    [&](const bb::Result &r) { result = r; });
			REQUIRE(Until([&] { return result.has_value(); }));
			return *result;
		}
		// Someone presses the key and speaks.
		bb::Result Say(const std::string &file = "say.wav") {
			Hear(file);
			const bb::Result result = Run("listen", bb::Source::KEYBOARD);
			Until([this] { return agent->Runner().Running("hear").empty(); });
			return result;
		}
		void Hear(const std::string &file = "say.wav") { agent->Runner().Run("hear " + file, bb::Source::CLI, {}, {}); }
		const bb::Status &State() { return agent->State(); }
	};
} // namespace

TEST_CASE("what is said is done") {
	Server server({"Look serious, please."});
	server.model = R"({"kind": "commands", "commands": [{"name": "emote", "args": ["serious"]}]})";
	Fixture f(server);
	CHECK(f.Say().ok);
	CHECK(server.Texts() == Lines{"Look serious, please."});
	CHECK(f.State().face == "serious");
	CHECK(f.State().message == "Look serious, please."); // the subtitle
	REQUIRE(f.lines.size() == 2);
	CHECK(Contains(f.lines[0], "heard: Look serious, please.  (1."));
	CHECK(f.lines[1] == "> emote serious");

	// The sound: from half a second before the speech to a little after it, as recorded.
	const Json sent = server.Last();
	CHECK(sent["model"] == "ears");
	CHECK(sent["input_audio"]["format"] == "wav");
	CHECK_FALSE(sent.contains("provider"));
	CHECK(server.Seconds() == doctest::Approx(1.3).epsilon(0.1));
	const std::string wav = Decode(sent["input_audio"]["data"]);
	CHECK(wav.substr(0, 4) == "RIFF");
	CHECK(Speech({0.5}).find(wav.substr(wav.size() / 2, 200)) != std::string::npos);
	CHECK(f.agent->Head().Controller().World().Raw("audio.cue")->value == MRS::Environment::FieldValue(std::string("command")));
}

TEST_CASE("a question gets an answer") {
	Server server({"Why is the sky blue?"});
	server.model = R"({"kind": "question", "commands": []})";
	Fixture f(server);
	CHECK(f.Say().ok);
	CHECK(server.Texts() == Lines{"Why is the sky blue?", "Why is the sky blue?"});
	CHECK(f.State().message == "Because of the air.");
	// Typed, it is still an error.
	CHECK_FALSE(f.Run("do why is the sky blue?").ok);
}

TEST_CASE("stop, pause and resume need no language model") {
	Server server({"Pause.", "Resume.", "Stop!", "stop"});
	Fixture f(server);
	REQUIRE(f.Run("task load tasks/wait.mrst").ok);
	REQUIRE(f.Run("task start").ok);
	REQUIRE(f.Until([&] { return f.State().task.state == bb::TaskState::RUNNING; }));
	CHECK(f.Say().ok);
	CHECK(f.State().task.state == bb::TaskState::PAUSED);
	CHECK(f.Say().ok);
	CHECK(f.State().task.state == bb::TaskState::RUNNING);
	CHECK(f.Say().ok);
	CHECK(f.State().task.state == bb::TaskState::STOPPED);
	CHECK(f.Say().ok); // also when nothing runs
	CHECK(server.Texts().empty());
}

TEST_CASE("stop ends what was said before") {
	Server server({"Take your time.", "Stop."});
	server.model = R"({"kind": "commands", "commands": [{"name": "exec", "args": ["slow"]}]})";
	Fixture f(server);
	f.Hear();
	std::optional<bb::Result> first;
	f.agent->Runner().Run("listen", bb::Source::KEYBOARD, {}, [&](const bb::Result &r) { first = r; });
	REQUIRE(f.Until([&] { return !f.agent->Runner().Running("exec").empty(); }));
	CHECK(f.Say().ok);
	CHECK(f.Until([&] { return first.has_value(); }));
	CHECK(f.State().running.empty());
}

TEST_CASE("a spoken yes gives permission") {
	Server server({"Show the devices.", "Yes.", "Yes."});
	server.model = R"({"kind": "commands", "commands": [{"name": "tree", "args": []}]})";
	Fixture f(server);
	const bb::Result asked = f.Say();
	CHECK(Contains(asked.message, "'yes' within 60 s"));
	CHECK(f.lines.back() == "? tree");
	CHECK(f.Say().ok);
	CHECK(f.lines.at(1) == "> tree");
	CHECK(f.Say().message == "nothing is waiting for a yes");
}

TEST_CASE("um is not the end") {
	Server server({"Um,", "Task start."});
	Fixture f(server);
	f.File("um.wav", Speech({0.2, 0.5}));
	CHECK(Contains(f.Say("um.wav").message, "no tasks"));
	CHECK(server.heard == 2);
	CHECK(f.lines.back() == "> task start");
}

TEST_CASE("there is an end to waiting and to talking") {
	Server server({"one", "two"});
	Fixture f(server, "use = pc\nlongest = 1\n");
	CHECK(f.Run("listen").message == "nobody spoke; 'microphone' shows what BB hears");
	CHECK(server.heard == 0);
	f.File("long.wav", Speech({3}));
	CHECK_FALSE(f.Say("long.wav").ok);
	CHECK(server.Seconds() == doctest::Approx(1.5).epsilon(0.05));
}

TEST_CASE("the next service takes over, and is paid for") {
	Server server({"show", "show"});
	Fixture f(server, "use = pc, cloud\n", kOff);
	server.cost = 0.001;
	CHECK(f.Say().ok);
	CHECK(f.lines.at(0) == "pc: not reachable; used cloud");
	CHECK(server.Last()["provider"]["zdr"] == true);
	CHECK(server.Key() == "Bearer secret");
	// 3.6 dollars an hour for 10 seconds, the least that is counted.
	const auto used = bb::llm::ReadUsage(f.folder + "/state", std::time(nullptr));
	CHECK(used.at("cloud").day.requests == 1);
	CHECK(used.at("cloud").day.cost == 10'000'000);
	server.cost = 0.02; // more than the settings say
	CHECK(f.Say().ok);
	CHECK(bb::llm::ReadUsage(f.folder + "/state", std::time(nullptr)).at("cloud").day.cost == 30'000'000);
	CHECK(
	    Contains(f.Say().message, "no speech service answered: pc: not reachable; cloud: its limit of $0.025 a day is reached"));
	CHECK(server.heard == 2);
}

TEST_CASE("speech is a cue only when that is turned on") {
	Server server({"Look serious.", "Show the devices."});
	server.model = R"({"kind": "commands", "commands": [{"name": "emote", "args": ["serious"]}]})";
	SUBCASE("off") {
		Fixture f(server);
		CHECK(f.Run("hear say.wav").ok);
		CHECK_FALSE(f.Until([&] { return server.heard > 0; }, 0.5));
		CHECK_FALSE(f.agent->Head().Controller().World().Raw("audio.cue").has_value());
	}
	SUBCASE("on") {
		Fixture f(server, "use = pc, cloud\nloud = yes\n");
		CHECK(f.Run("hear say.wav").ok);
		CHECK(f.Until([&] { return f.State().face == "serious"; }));
		REQUIRE(f.Until([&] { return f.agent->Runner().Running("listen").empty(); }));
		CHECK(f.State().message == "Look serious.");
		// What needs a yes is on the display, because nobody typed anything.
		server.model = R"({"kind": "commands", "commands": [{"name": "tree", "args": []}]})";
		CHECK(f.Run("hear say.wav").ok);
		CHECK(f.Until([&] { return Contains(f.State().message, "? tree\nnothing has run yet; 'yes' within"); }));
	}
	SUBCASE("on, but never for the cloud") {
		Fixture f(server, "use = pc, cloud\nloud = yes\n", kOff);
		CHECK(f.Run("hear say.wav").ok);
		CHECK(f.Until([&] { return f.State().message == "no speech service answered: pc: not reachable"; }));
		CHECK(server.heard == 0);
	}
}

TEST_CASE("BB does not listen to itself, or twice at once") {
	Server server({});
	Fixture f(server);
	const auto play = f.agent->Runner().Run("play say.wav", bb::Source::CLI, {}, {});
	REQUIRE(f.agent->Runner().Running("play").size() == 1);
	CHECK(Contains(f.Run("listen").message, "BB plays sound"));
	f.agent->Runner().Cancel(play);
	std::optional<bb::Result> first;
	const auto id = f.agent->Runner().Run("listen", bb::Source::CLI, {}, [&](const bb::Result &r) { first = r; });
	CHECK(f.Run("listen").message == "BB is listening already");
	SUBCASE("cancelled, it can listen again") {
		f.agent->Runner().Cancel(id);
		CHECK(f.Run("listen").message == "nobody spoke; 'microphone' shows what BB hears");
	}
	SUBCASE("sound that starts later ends it") {
		f.agent->Runner().Run("play say.wav", bb::Source::CLI, {}, {});
		CHECK(f.Until([&] { return first.has_value(); }));
		CHECK(Contains(first->message, "started to play"));
	}
}

TEST_CASE("mistakes in voice.conf") {
	Server server({});
	Fixture f(server);
	const std::string good = "[service pc]\nurl = " + kOff + "\nmodel = m\nprivate = yes\n";
	const auto problem = [&f](const std::string &text) {
		f.File("voice.local.conf", text);
		return f.Run("listen").message;
	};
	CHECK(problem("[listen]\nwait = 0,5\n") == "voice.local.conf line 2: expected a number from 1 to 60");
	CHECK(problem("[listen]\nuse = nobody\n") == "[listen] in voice.conf uses 'nobody', but there is no [service nobody]");
	CHECK(problem("[listen]\nuse =\n") == "[listen] in voice.conf names no service that may be used");
	CHECK(problem("[service pc]\ntype = claude\n") == "voice.local.conf line 2: unknown setting 'type'");
	CHECK(problem("[service x]\nurl = " + kOff + "\nmodel = m\n") ==
	      "[service x] in voice.conf needs a price, also when it is free");
	CHECK(problem("[ear]\n") == "voice.local.conf line 1: a section is [service NAME] or [listen]");
	fs::copy_file(std::string(BB_SOURCE_DIR) + "/config/voice.conf", f.folder + "/voice.conf",
	              fs::copy_options::overwrite_existing);
	CHECK(problem("[listen]\nwait = 1\n") == "nobody spoke; 'microphone' shows what BB hears");
}
