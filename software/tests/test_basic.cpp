// show, play, exec and api, with a configuration of their own. The API calls go to a server in this process.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

#include "bb/Agent.h"
#include "bb/Devices.h"
#include "bb/Modules.h"

namespace {
	namespace fs = std::filesystem;
	using Lines = std::vector<std::string>;

	struct Fixture {
		std::string folder;
		std::unique_ptr<bb::Agent> agent;
		Lines lines; // what the last command printed

		explicit Fixture(const std::string &config, const std::string &local = {}) {
			char path[] = "/tmp/bb-basic-XXXXXX";
			REQUIRE(mkdtemp(path));
			folder = path;
			for (const char *file : {"bb.mrsd", "ports.txt"})
				fs::copy(std::string(BB_SOURCE_DIR) + "/config/" + file, folder);
			Write("commands.conf", config);
			if (!local.empty())
				Write("commands.local.conf", local);
			// A computer with only an HDMI display; see test_devices.cpp.
			File("sys/class/drm/card0-HDMI-A-1/status", "connected\n");
			setenv("BB_SCAN_ROOT", folder.c_str(), 1);
			setenv("HOME", "/nowhere", 1);
			agent = std::make_unique<bb::Agent>(folder, bb::MakeModules());
		}
		~Fixture() {
			agent.reset();
			fs::remove_all(folder);
		}

		void Write(const std::string &name, const std::string &text, fs::perms mode = fs::perms(0600)) {
			std::ofstream(folder + "/" + name) << text;
			fs::permissions(folder + "/" + name, mode);
		}
		void File(const std::string &path, const std::string &text) {
			fs::create_directories(fs::path(folder + "/" + path).parent_path());
			std::ofstream(folder + "/" + path) << text;
		}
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
		bb::Result Run(const std::string &line) {
			lines.clear();
			std::optional<bb::Result> result;
			agent->Runner().Run(
			    line, bb::Source::CLI, [&](const std::string &text) { lines.push_back(text); },
			    [&](const bb::Result &r) { result = r; });
			REQUIRE(Until([&] { return result.has_value(); }));
			return *result;
		}
		std::string Error(const std::string &line) {
			const bb::Result result = Run(line);
			CHECK_FALSE(result.ok);
			return result.message;
		}
	};

	bool Contains(const std::string &text, const std::string &part) {
		return text.find(part) != std::string::npos;
	}

	// Answers every request with the same text, and keeps the last request.
	class Server {
	  public:
		explicit Server(std::string answer) : answer_(std::move(answer)) {
			fd_ = socket(AF_INET, SOCK_STREAM, 0);
			sockaddr_in address{};
			address.sin_family = AF_INET;
			address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			socklen_t size = sizeof address;
			REQUIRE(bind(fd_, reinterpret_cast<sockaddr *>(&address), size) == 0);
			REQUIRE(listen(fd_, 4) == 0);
			REQUIRE(getsockname(fd_, reinterpret_cast<sockaddr *>(&address), &size) == 0);
			url = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) + "/v1";
			thread_ = std::thread([this] { Serve(); });
		}
		~Server() {
			stop_ = true;
			thread_.join();
			close(fd_);
		}

		std::string url;
		std::atomic<int> requests{0};
		std::string request; // complete when `requests` has gone up

	  private:
		void Serve() {
			while (!stop_) {
				pollfd ready{fd_, POLLIN, 0};
				if (poll(&ready, 1, 20) != 1)
					continue;
				const int client = accept(fd_, nullptr, nullptr);
				std::string text;
				char data[4096];
				while (!Complete(text)) {
					const ssize_t n = recv(client, data, sizeof data, 0);
					if (n <= 0)
						break;
					text.append(data, static_cast<std::size_t>(n));
				}
				request = text;
				++requests;
				if (answer_.empty()) // never answers
					while (!stop_ && recv(client, data, sizeof data, MSG_DONTWAIT) != 0)
						std::this_thread::sleep_for(std::chrono::milliseconds(5));
				for (std::size_t sent = 0; sent < answer_.size();) {
					const ssize_t n = send(client, answer_.data() + sent, answer_.size() - sent, MSG_NOSIGNAL);
					if (n <= 0)
						break;
					sent += static_cast<std::size_t>(n);
				}
				close(client);
			}
		}
		static bool Complete(const std::string &text) {
			const std::size_t head = text.find("\r\n\r\n");
			if (head == std::string::npos)
				return false;
			const std::size_t length = text.find("Content-Length: ");
			return length == std::string::npos || text.size() >= head + 4 + std::stoul(text.substr(length + 16));
		}

		std::string answer_;
		int fd_ = -1;
		std::atomic<bool> stop_{false};
		std::thread thread_;
	};

	std::string Http(const std::string &status, const std::string &body, const std::string &headers = {}) {
		return "HTTP/1.1 " + status + "\r\nConnection: close\r\n" + headers + "\r\n" + body;
	}
} // namespace

TEST_CASE("the configuration in the repository is valid") {
	Fixture f(bb::Agent(std::string(BB_SOURCE_DIR) + "/config", bb::MakeModules()).ReadFile("commands.conf"));
	CHECK(f.Run("exec").ok);
	CHECK(f.lines.size() == 2);
	CHECK(f.Run("exec disk").ok);
	CHECK(f.Run("api").ok);
}

TEST_CASE("show puts text on a display") {
	Fixture f("");
	const std::string &shown = f.agent->State().message; // what the HDMI display does with its text
	CHECK(f.Run("show hello  there").ok);
	CHECK(shown == "hello there");
	CHECK(f.Run("show 'one\\n\\ntwo' \x1b[2J").ok);
	CHECK(shown == "one\n\ntwo  [2J");
	CHECK(f.Run("show --on display named").ok);
	CHECK(shown == "named");
	CHECK(Contains(f.Error("show --on wall text"), "no display 'wall'"));
	CHECK(Contains(f.Error("show --on"), "needs the name"));
	CHECK(shown == "named");
	CHECK(f.Run("show").ok);
	CHECK(shown.empty());

	f.File("sys/class/drm/card0-HDMI-A-1/status", "disconnected\n");
	CHECK(f.Run("scan").ok);
	CHECK(f.Error("show hello") == "display 'display' is not connected");
}

TEST_CASE("play starts the player for the type of file on a speaker") {
	Fixture f("[player wav]\nrun = printf '%s\\n' {device} {file}\n[player raw]\nrun = cat {file}\n");
	f.Write("a b.WAV", "x");
	f.Write("a.ogg", "x");
	CHECK(f.Error("play 'a b.WAV'") == "no speaker found");
	// Sound in the HDMI display, which is the default, and a USB speaker.
	f.File("proc/asound/card0/eld#0.3", "sad_count 1\n");
	f.File("proc/asound/card0/pcm3p/info", "");
	const std::string usb = "sys/bus/usb/devices/1-2/";
	f.File(usb + "idVendor", "0d8c\n");
	f.File(usb + "idProduct", "0014\n");
	f.File(usb + "bDeviceClass", "00\n");
	f.File(usb + "1-2:1.0/bInterfaceClass", "01\n");
	f.File(usb + "1-2:1.0/bInterfaceSubClass", "01\n");
	f.File(usb + "1-2:1.0/bInterfaceProtocol", "00\n");
	f.File(usb + "1-2:1.0/sound/card1/number", "\n");
	f.File("proc/asound/card1/pcm0p/info", "");
	CHECK(f.Run("scan").ok);
	CHECK(f.Run("play 'a b.WAV'").ok);
	CHECK(f.lines == Lines{"default", f.folder + "/a b.WAV"});
	CHECK(f.Run("play --on speaker_2 '" + f.folder + "/a b.WAV'").ok);
	CHECK(f.lines == Lines{"plughw:1,0", f.folder + "/a b.WAV"});
	CHECK(Contains(f.Error("play --on horn 'a b.WAV'"), "no speaker 'horn'"));
	CHECK(f.Error("play a.ogg") == "no player for a.ogg; commands.conf has: raw, wav");
	CHECK(Contains(f.Error("play missing.wav"), "No such file"));
	CHECK(Contains(f.Error("play ."), "not a file"));
	CHECK(Contains(f.Error("play"), "usage"));
	f.Write("commands.conf", "[player wav]\nrun = aplay\n");
	CHECK(Contains(f.Error("play 'a b.WAV'"), "needs a run setting with {file}"));
}

TEST_CASE("exec runs only what the configuration names") {
	Fixture f("[program where]\nrun = pwd\nfolder = /\nhelp = the folder\n"
	          "[program say]\nrun = echo said\narguments = yes\n"
	          "[program slow]\nrun = sleep 30\ntimeout = 0.1\n"
	          "[program long]\nrun = sleep 30\n"
	          "[program own]\nrun = ./own.sh\n"
	          "[program gone]\nrun = /nowhere/at-all\n");
	f.Write("own.sh", "#!/bin/sh\necho mine\n", fs::perms(0700));
	CHECK(f.Run("exec").ok);
	CHECK(f.lines == Lines{"gone", "long", "own", "say", "slow", "where  the folder"});
	CHECK(f.Run("exec where").ok);
	CHECK(f.lines == Lines{"/"});
	CHECK(f.Run("exec own").ok);
	CHECK(f.lines == Lines{"mine"});
	CHECK(f.Run("exec say '$(id); ls' \"*\"").ok);
	CHECK(f.lines == Lines{"said $(id); ls *"});
	CHECK(Contains(f.Error("exec where now"), "takes no arguments"));
	CHECK(Contains(f.Error("exec /bin/ls"), "no program '/bin/ls'"));
	CHECK(Contains(f.Error("exec ls"), "no program 'ls'"));
	CHECK(Contains(f.Error("exec slow"), "took too long"));
	CHECK(Contains(f.Error("exec gone"), "cannot start"));

	std::string message;
	const auto id = f.agent->Runner().Run("exec long", bb::Source::CLI, {}, [&](const bb::Result &r) { message = r.message; });
	f.agent->Tick();
	CHECK(f.agent->State().running == Lines{"exec long"});
	CHECK(f.agent->Runner().Cancel(id));
	CHECK(message == "cancelled");
}

TEST_CASE("the local configuration replaces entries of the same name") {
	Fixture f("[program a]\nrun = echo first\n[program b]\nrun = echo b\n", "[program a]\nrun = echo second\n");
	CHECK(f.Run("exec a").ok);
	CHECK(f.lines == Lines{"second"});
	CHECK(f.Run("exec b").ok);
	f.Write("commands.local.conf", "[program a]\nrun = echo third\n"); // read without a restart
	CHECK(f.Run("exec a").ok);
	CHECK(f.lines == Lines{"third"});
}

TEST_CASE("mistakes in the configuration are named") {
	const auto error = [](const std::string &config) { return Fixture(config).Error("exec x"); };
	CHECK(error("\n[program a]\nrum = x\n") == "commands.conf line 3: unknown setting 'rum'");
	CHECK(Contains(error("[thing]\n"), "line 1: a section is"));
	CHECK(Contains(error("[program a\n"), "missing ]"));
	CHECK(Contains(error("run = x\n"), "before the first section"));
	CHECK(Contains(error("[program a]\nrun\n"), "expected NAME = VALUE"));
	CHECK(Contains(error("[program a]\nrun = 'x\n"), "missing closing"));
	CHECK(Contains(error("[program a]\nhelp = x\n"), "has no run"));
	CHECK(Contains(error("[program a]\nrun = x\n[program a]\n"), "twice"));
	CHECK(Contains(error("[program a]\ntimeout = soon\n"), "number of seconds"));
	CHECK(Contains(error("[api a]\nurl = file:///etc/passwd\n"), "https://"));
	CHECK(Contains(error("[api a]\nurl = https://me:secret@host/\n"), "key_file"));
	CHECK(Contains(error("[api a]\nurl = https://host/\nkey_file = key\n"), "starts with /"));
	CHECK(Contains(error("[api a]\nurl = http://host/\nkey_file = /key\n"), "unencrypted"));
	CHECK(Contains(error("[api a]\nurl = http://localhost.example/\nkey_file = /key\n"), "unencrypted"));
}

TEST_CASE("api sends fields and prints the answer") {
	Server server(Http("200 OK", "one\n\ntwo\n"));
	Fixture f("[api get]\nurl = " + server.url + "?a=1\n[api form]\nsend = form\nurl = " + server.url +
	          "\n[api json]\nsend = json\nmethod = PUT\nurl = " + server.url + "\n");
	CHECK(f.Run("api").ok);
	CHECK(f.lines == Lines{"form", "get", "json"});
	CHECK(f.Run("api get q=x&z f=@/etc/passwd").ok);
	CHECK(f.lines == Lines{"one", "", "two"});
	// Versions of curl differ in the case of %2F.
	const bool upper = server.request.find("GET /v1?a=1&q=x%26z&f=%40%2Fetc%2Fpasswd HTTP") == 0;
	const bool lower = server.request.find("GET /v1?a=1&q=x%26z&f=%40%2fetc%2fpasswd HTTP") == 0;
	CHECK((upper || lower));
	CHECK(f.Run("api form q=1").ok);
	CHECK(server.request.find("POST /v1 HTTP") == 0);
	CHECK(Contains(server.request, "\r\n\r\nq=1"));
	CHECK(f.Run("api form").ok);
	CHECK(server.request.find("POST /v1 HTTP") == 0);
	CHECK(f.Run("api json 'text=say \"hi\"' b=2").ok);
	CHECK(server.request.find("PUT /v1 HTTP") == 0);
	CHECK(Contains(server.request, "Content-Type: application/json"));
	CHECK(Contains(server.request, "\r\n\r\n{\"text\":\"say \\\"hi\\\"\",\"b\":\"2\"}"));
	CHECK(f.Run("api json").ok);
	CHECK(Contains(server.request, "\r\n\r\n{}"));

	const int before = server.requests;
	CHECK(Contains(f.Error("api get @/etc/passwd"), "usage"));
	CHECK(Contains(f.Error("api get --output=/tmp/x '=y'"), "usage"));
	CHECK(Contains(f.Error("api " + server.url), "no API"));
	CHECK(server.requests == before);
}

TEST_CASE("api takes its key from a private file and never shows it") {
	Server server(Http("200 OK", "fine\n"));
	Fixture f("");
	const std::string key = f.folder + "/key";
	f.Write("commands.conf", "[api a]\nurl = " + server.url + "\nkey_file = " + key + "\n");
	CHECK(Contains(f.Error("api a"), "cannot read the key file"));
	f.Write("key", "Authorization: Bearer hunter2\n", fs::perms(0644));
	CHECK(Contains(f.Error("api a"), "chmod 600"));
	f.Write("key", "hunter2\n");
	const std::string bad = f.Error("api a");
	CHECK(Contains(bad, "needs lines like"));
	CHECK_FALSE(Contains(bad, "hunter2"));
	f.Write("key", "\n");
	CHECK(Contains(f.Error("api a"), "is empty"));
	CHECK(server.requests == 0);

	f.Write("key", "Authorization: Bearer hunter2\n");
	CHECK(f.Run("api a").ok);
	CHECK(Contains(server.request, "\r\nAuthorization: Bearer hunter2\r\n"));
	CHECK(f.lines == Lines{"fine"});
	for (const std::string &line : bb::WriteStatus(f.agent->State()))
		CHECK_FALSE(Contains(line, "hunter2"));
}

TEST_CASE("api reports what went wrong") {
	{
		Server server(Http("404 Not Found", "no such thing"));
		Fixture f("[api a]\nurl = " + server.url + "\n");
		CHECK(f.Error("api a") == "a answered with HTTP status 404");
		CHECK(f.lines == Lines{"no such thing"});
	}
	{
		Server other(Http("200 OK", ""));
		Server server(Http("302 Found", "", "Location: " + other.url + "\r\n"));
		Fixture f("[api a]\nurl = " + server.url + "\n");
		CHECK(f.Error("api a") == "a answered with HTTP status 302");
		CHECK(other.requests == 0);
	}
	{
		Server server(Http("200 OK", std::string(3 * 1024 * 1024, 'x')));
		Fixture f("[api a]\nurl = " + server.url + "\n");
		CHECK(Contains(f.Error("api a"), "sent too much"));
	}
	{
		Server server("");
		Fixture f("[api a]\ntimeout = 0.2\nurl = " + server.url + "\n");
		CHECK(f.Error("api a") == "a: curl took too long and was stopped");
		f.Write("commands.conf", "[api a]\nurl = " + server.url + "\n");
		std::string message;
		const int before = server.requests;
		const auto id = f.agent->Runner().Run("api a", bb::Source::CLI, {}, [&](const bb::Result &r) { message = r.message; });
		CHECK(f.Until([&] { return server.requests > before; }));
		CHECK(f.agent->Runner().Cancel(id));
		CHECK(message == "cancelled");
	}
	Fixture f("[api a]\nurl = http://127.0.0.1:1/\n");
	CHECK(Contains(f.Error("api a"), "a: (7)"));
}
