// The network command API: keys, certificates and connections, then the real programs with curl as the device.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <netinet/in.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#include "Assets.h"
#include "Certificates.h"
#include "Connections.h"
#include "Json.h"
#include "Keys.h"
#include "bb/Client.h"

namespace {
	namespace fs = std::filesystem;
	const std::string kBin = BB_BIN_DIR;

	struct Folder {
		std::string path;
		Folder() {
			char name[] = "/tmp/bb-test-XXXXXX";
			REQUIRE(mkdtemp(name));
			path = name;
		}
		~Folder() { fs::remove_all(path); }
	};

	std::string Read(const std::string &path) {
		std::ifstream in(path);
		std::ostringstream text;
		text << in.rdbuf();
		return text.str();
	}
	void Write(const std::string &path, const std::string &text) {
		std::ofstream(path) << text;
	}

	struct Output {
		int status;
		std::string text;
	};
	Output Shell(const std::string &command) {
		FILE *pipe = popen((command + " 2>&1").c_str(), "r");
		REQUIRE(pipe);
		std::string text;
		char data[4096];
		while (const std::size_t n = fread(data, 1, sizeof data, pipe))
			text.append(data, n);
		const int status = pclose(pipe);
		return {WIFEXITED(status) ? WEXITSTATUS(status) : -1, text};
	}

	bool Until(const std::function<bool()> &done) {
		for (int i = 0; i < 500; ++i) {
			if (done())
				return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		return false;
	}

	int FreePort() {
		const int fd = socket(AF_INET, SOCK_STREAM, 0);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		socklen_t size = sizeof address;
		REQUIRE(bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0);
		REQUIRE(getsockname(fd, reinterpret_cast<sockaddr *>(&address), &size) == 0);
		close(fd);
		return ntohs(address.sin_port);
	}

	pid_t Spawn(const std::vector<std::string> &args, const std::string &log) {
		const pid_t pid = fork();
		if (pid == 0) {
			if (!freopen(log.c_str(), "w", stderr))
				_exit(126);
			std::vector<char *> argv;
			for (const std::string &arg : args)
				argv.push_back(const_cast<char *>(arg.c_str()));
			argv.push_back(nullptr);
			execv(argv[0], argv.data());
			_exit(127);
		}
		return pid;
	}
	void End(pid_t pid) {
		kill(pid, SIGTERM);
		waitpid(pid, nullptr, 0);
	}

	// bb-agent and bb-network, with a config folder of their own.
	struct Programs {
		Folder folder;
		const std::string config = folder.path + "/config", network = folder.path + "/network", assets = folder.path + "/assets",
		                  log = folder.path + "/log";
		const int port = FreePort();
		pid_t agent, server;

		Programs() {
			fs::copy(std::string(BB_SOURCE_DIR) + "/config", config, fs::copy_options::recursive);
			Write(config + "/commands.local.conf", "[program sleep]\nrun = sleep 30\n[program bytes]\nrun = printf '\\377\"x'\n");
			setenv("BB_CONFIG", config.c_str(), 1);
			setenv("BB_NETWORK", network.c_str(), 1);
			setenv("BB_ASSETS", assets.c_str(), 1);
			setenv("BB_SOCKET", (folder.path + "/agent.sock").c_str(), 1);
			// A computer with only an HDMI display; see test_devices.cpp.
			const std::string hdmi = folder.path + "/root/sys/class/drm/card0-HDMI-A-1";
			fs::create_directories(hdmi);
			Write(hdmi + "/status", "connected\n");
			setenv("BB_SCAN_ROOT", (folder.path + "/root").c_str(), 1);
			agent = Spawn({kBin + "/bb-agent"}, folder.path + "/agent.log");
			REQUIRE(Until([] { return Shell(kBin + "/bb run status").status == 0; }));
			server = Spawn({kBin + "/bb-network", "--port", std::to_string(port)}, log);
		}
		~Programs() {
			End(server);
			End(agent);
		}

		std::string Key(const std::string &name, const std::string &level) {
			const Output out = Shell(kBin + "/bb key add " + name + " " + level + " 2>/dev/null; true");
			REQUIRE(out.text.size() == 68);
			return out.text.substr(0, 67);
		}
		void WaitOpen() {
			REQUIRE(Until([&] { return Read(log).find("open on port") != std::string::npos; }));
		}
		std::string Curl(const std::string &key, const std::string &path, const std::string &more = "") {
			return "curl -sS --noproxy '*' --max-time 20 -w '%{http_code}' --cacert " + network +
			       "/bb.crt -H 'Authorization: Bearer " + key + "' " + more + " https://localhost:" + std::to_string(port) + path;
		}
		std::string Ask(const std::string &key, const std::string &path, const std::string &more = "") {
			return Shell(Curl(key, path, more)).text;
		}
		std::string Run(const std::string &key, const std::string &line) {
			Write(folder.path + "/body", line);
			return Ask(key, "/v1/run", "--data-binary @" + folder.path + "/body");
		}
		std::string Tasks(const std::string &key, const std::string &text, const std::string &method = "POST") {
			Write(folder.path + "/body", text);
			return Ask(key, "/v1/tasks", "-X " + method + " --data-binary @" + folder.path + "/body");
		}
	};

	bool Has(const std::string &text, const std::string &part) {
		return text.find(part) != std::string::npos;
	}
	bool Ends(const std::string &text, const std::string &end) {
		return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
	}

	std::string Task(const std::string &id, const std::string &action) {
		return "# a comment\nT: T_A " + id + " 1 0 C_1 C_2 A_1..2/\nC_1: C_N/\nC_2: C_N/\nA_1: " + action + "/\nA_2: A_N/\n\n";
	}
} // namespace

TEST_CASE("keys are kept as hashes, in files that only this user can read") {
	Folder folder;
	const std::string path = folder.path + "/a/network";
	bb::KeyStore keys(path);
	CHECK(keys.All().empty());
	CHECK_FALSE(keys.Find("bb_x"));
	const std::string secret = keys.Add("laptop", bb::Level::CONTROL);
	const std::string other = keys.Add("phone", bb::Level::WATCH);
	CHECK(secret != other);
	CHECK_FALSE(Has(Read(path + "/keys"), secret));
	CHECK_FALSE(Has(Read(path + "/keys"), secret.substr(3)));
	REQUIRE(keys.Find(secret));
	CHECK(keys.Find(secret)->name == "laptop");
	CHECK(keys.Find(other)->level == bb::Level::WATCH);
	CHECK_FALSE(keys.Find(""));
	CHECK_FALSE(keys.Find(keys.All()[0].hash));
	CHECK_THROWS(keys.Add("laptop", bb::Level::WATCH));
	CHECK_THROWS(keys.Add("two words", bb::Level::WATCH));
	CHECK_THROWS(keys.Add("", bb::Level::WATCH));

	struct stat info;
	REQUIRE(stat((path + "/keys").c_str(), &info) == 0);
	CHECK((info.st_mode & 0777) == 0600);
	REQUIRE(stat(path.c_str(), &info) == 0);
	CHECK((info.st_mode & 0777) == 0700);

	CHECK(keys.Remove("laptop"));
	CHECK_FALSE(keys.Remove("laptop"));
	CHECK_FALSE(keys.Find(secret));
	CHECK(keys.Find(other));

	chmod((path + "/keys").c_str(), 0644);
	CHECK_THROWS(keys.Find(other));
	chmod((path + "/keys").c_str(), 0600);
	Write(path + "/keys", "phone everything 123\n");
	CHECK_THROWS(keys.All());
}

TEST_CASE("only addresses inside a local network are let in") {
	for (const char *address : {"127.0.0.1", "10.1.2.3", "172.16.0.1", "172.31.255.255", "192.168.1.20", "169.254.3.4"})
		CHECK_MESSAGE(bb::IsLocalAddress(address), address);
	for (const char *address : {"8.8.8.8", "172.15.0.1", "172.32.0.1", "192.169.0.1", "100.64.0.1", "0.0.0.0", "::1", ""})
		CHECK_FALSE_MESSAGE(bb::IsLocalAddress(address), address);
}

TEST_CASE("connections that send no request are limited and closed") {
	const int listener = socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	socklen_t size = sizeof address;
	REQUIRE(bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0);
	REQUIRE(listen(listener, 32) == 0);
	REQUIRE(getsockname(listener, reinterpret_cast<sockaddr *>(&address), &size) == 0);
	struct Pair {
		int device, server, port;
	};
	const auto open = [&] {
		Pair pair{socket(AF_INET, SOCK_STREAM, 0), -1, 0};
		REQUIRE(connect(pair.device, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0);
		sockaddr_in peer{};
		socklen_t length = sizeof peer;
		pair.server = accept(listener, reinterpret_cast<sockaddr *>(&peer), &length);
		pair.port = ntohs(peer.sin_port);
		return pair;
	};
	bb::Connections connections(std::chrono::milliseconds(50));
	std::vector<Pair> pairs;
	for (std::size_t i = 0; i < bb::Connections::kMaxPerAddress; ++i) {
		pairs.push_back(open());
		CHECK(connections.Open(pairs.back().server));
	}
	pairs.push_back(open());
	CHECK_FALSE(connections.Open(pairs.back().server));

	const bb::Connection taken = connections.Take("127.0.0.1", pairs[0].port); // its request arrived
	CHECK_FALSE(taken.Closed());
	CHECK(connections.Open(pairs.back().server));
	std::this_thread::sleep_for(std::chrono::milliseconds(60));
	connections.Expire();
	char byte;
	CHECK(recv(pairs[1].device, &byte, 1, MSG_DONTWAIT) == 0); // closed
	CHECK(recv(pairs[0].device, &byte, 1, MSG_DONTWAIT) == -1);
	close(pairs[0].device);
	CHECK(Until([&] { return taken.Closed(); }));
	CHECK(connections.Take("127.0.0.1", 1).Closed());
	for (const Pair &pair : pairs)
		close(pair.server);
	for (std::size_t i = 1; i < pairs.size(); ++i)
		close(pairs[i].device);
	close(listener);
}

TEST_CASE("bb.crt stays the same, and is not made again when half of the pair is lost") {
	Folder folder;
	const std::string path = folder.path + "/network";
	const bb::ServerCertificate first = bb::CertificateAuthority(path).Issue({"192.168.1.7"});
	const std::string copy = Read(path + "/bb.crt");
	CHECK(Has(copy, "BEGIN CERTIFICATE"));
	const bb::ServerCertificate second = bb::CertificateAuthority(path).Issue({"192.168.1.8"});
	CHECK(first.certificate != second.certificate);
	CHECK(Read(path + "/bb.crt") == copy);
	fs::remove(path + "/bb.crt");
	CHECK_THROWS(bb::CertificateAuthority(path));
}

TEST_CASE("answers are valid JSON whatever a program prints") {
	CHECK(bb::JsonText("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\u000a\\u0001\"");
	CHECK(bb::JsonText("sm\xC4\x93j\xC4\x81s \xF0\x9F\x98\x80") == "\"sm\xC4\x93j\xC4\x81s \xF0\x9F\x98\x80\"");
	const std::string bad = "\xEF\xBF\xBD";
	CHECK(bb::JsonText("\xFF") == "\"" + bad + "\"");
	CHECK(bb::JsonText("\xC4") == "\"" + bad + "\"");
	CHECK(bb::JsonText("\xC0\x80") == "\"" + bad + bad + "\"");
	CHECK(bb::JsonText("\xED\xA0\x80") == "\"" + bad + bad + bad + "\"");
	CHECK(bb::JsonResult(bb::Result::Error("no"), {"a", "b"}) == "{\"ok\":false,\"message\":\"no\",\"output\":[\"a\",\"b\"]}\n");
	CHECK(Has(bb::JsonStatus({}), "\"temperature\":null"));
}

TEST_CASE("assets are kept whole, inside their folder and within the limits") {
	Folder folder;
	const std::string path = folder.path + "/assets";
	bb::AssetStore store(path, {10, 15, 0});
	const auto put = [&](const std::string &name, const std::string &text) {
		try {
			bb::AssetStore::Upload upload(store, name);
			upload.Write(text.data(), text.size());
			upload.Finish();
			return 200;
		} catch (const bb::AssetError &e) {
			return e.status;
		}
	};
	CHECK(store.List().empty());
	CHECK(put("a/b c.wav", "12345") == 200);
	CHECK(put("t.mrst", "abc") == 200);
	REQUIRE(store.List().size() == 2);
	CHECK(store.List()[0].path == "a/b c.wav");
	CHECK(store.List()[1].hash == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	CHECK(put("t.mrst", "abcd") == 200); // the hash follows a change
	CHECK(store.List()[1].size == 4);
	CHECK(store.List()[1].hash == "88d4266fd4e6338d13b845fcf289579d209c897823b9217da3e161936f031589");

	for (const char *bad : {"", "/etc/x", "../x", "a/../../x", "a//x", "a/", ".x", "a/.x", "a\\x", "a\nx", "."})
		CHECK_MESSAGE(put(bad, "x") == 400, bad);
	CHECK(put(std::string(201, 'x'), "x") == 400);
	CHECK(put("a", "x") == 409);
	CHECK(put("t.mrst/x", "x") == 409);
	fs::create_directory_symlink(folder.path, path + "/link");
	CHECK(put("link/x", "x") == 409);
	CHECK_FALSE(fs::exists(folder.path + "/x"));

	CHECK(put("t.mrst", "12345678901") == 413);
	CHECK(put("big", "1234567") == 507);
	CHECK(Read(path + "/t.mrst") == "abcd");
	CHECK(put("t.mrst", "1234567890") == 200); // the old one does not count
	{
		bb::AssetStore::Upload upload(store, "a/b c.wav");
		upload.Write("x", 1);
		CHECK(put("other", "x") == 503);
	}
	CHECK(Read(path + "/a/b c.wav") == "12345");
	CHECK_FALSE(fs::exists(path + "/.upload"));

	store.Remove("a/b c.wav");
	CHECK_FALSE(fs::exists(path + "/a"));
	CHECK_THROWS_AS(store.Remove("a/b c.wav"), bb::AssetError);
	CHECK_THROWS_AS(store.Remove("../x"), bb::AssetError);

	bb::AssetStore full(path, {10, 100, std::uint64_t{1} << 62});
	CHECK_THROWS_AS(bb::AssetStore::Upload(full, "x").Write("x", 1), bb::AssetError);
}

TEST_CASE("a device sends commands and tasks with its key") {
	Programs bb;
	REQUIRE(Until([&] { return Has(Read(bb.log), "no port is open"); }));
	CHECK(Shell(bb.Curl("x", "/v1/status", "-k")).status == 7); // nothing listens yet
	const std::string control = bb.Key("laptop", "control"), watch = bb.Key("phone", "watch");
	bb.WaitOpen();
	CHECK(Shell(kBin + "/bb key list").text == "laptop  control\nphone  watch\n");

	SUBCASE("commands") {
		CHECK(bb.Run(control, "show \"Hello from the PC\"\n") == "{\"ok\":true,\"message\":\"\",\"output\":[]}\n200");
		std::string status = bb.Ask(watch, "/v1/status");
		CHECK(Has(status, "\"message\":\"Hello from the PC\""));
		CHECK(Has(status, "\"source\":\"network\""));
		CHECK(Ends(status, "}\n200"));
		CHECK(Has(bb.Run(control, "nonsense"), "\"ok\":false,\"message\":\"unknown command 'nonsense'"));
		CHECK(Has(bb.Run(control, "exec bytes"), "\xEF\xBF\xBD\\\"x"));
		CHECK(Ends(bb.Run(control, "help\nstatus"), "\n400"));
		CHECK(Ends(bb.Run(control, ""), "\n400"));
		CHECK(Ends(bb.Run(control, "show " + std::string(60 * 1024, 'x')), "\n200"));
		CHECK(Ends(bb.Run(control, std::string(70 * 1024, 'x')), "\n413"));
		CHECK(Has(Read(bb.log), "laptop: show \"Hello from the PC\""));
		CHECK_FALSE(Has(Read(bb.log), control));
	}
	SUBCASE("a key that may only watch") {
		CHECK(Has(bb.Run(watch, "tree"), "\"ok\":true"));
		CHECK(Has(bb.Run(watch, "task list"), "\"ok\":true"));
		for (const char *line : {"show hi", "task start", "exec memory", "scan", "emote"})
			CHECK_MESSAGE(Ends(bb.Run(watch, line), "\n403"), line);
		CHECK(Ends(bb.Tasks(watch, Task("op.1", "A_W 1")), "\n403"));
		CHECK(Has(bb.Run(control, "task list"), "no tasks are loaded"));
	}
	SUBCASE("requests that are refused") {
		CHECK(Ends(bb.Ask("bb_wrong", "/v1/status"), "\n401"));
		CHECK(Ends(Shell("curl -sS --noproxy '*' -w '%{http_code}' --cacert " + bb.network +
		                 "/bb.crt https://localhost:" + std::to_string(bb.port) + "/v1/status")
		               .text,
		           "\n401"));
		CHECK(Ends(bb.Ask(control, "/"), "\n404"));
		CHECK(Ends(bb.Ask(control, "/v1/run"), "\n405"));
		CHECK(Ends(bb.Ask(control, "/v1/run", "-F a=b"), "\n415"));
		for (int i = 0; i < 9; ++i)
			bb.Ask("bb_wrong", "/v1/status");
		CHECK(Ends(bb.Ask("bb_wrong", "/v1/status"), "\n429"));
		CHECK(Ends(bb.Ask(control, "/v1/status"), "\n200")); // a good key still works from there
		// Without bb.crt, curl does not trust the server; without HTTPS there is no answer.
		CHECK(Shell("curl -sS --noproxy '*' https://localhost:" + std::to_string(bb.port)).status == 60);
		CHECK(Shell("curl -sS --noproxy '*' http://localhost:" + std::to_string(bb.port)).status != 0);
	}
	SUBCASE("tasks") {
		CHECK(Has(bb.Tasks(control, Task("op.1", "A_W 0.1") + Task("op.2", "A_RUN \"show 'from a task'\"")), "2 tasks added"));
		CHECK(Has(bb.Tasks(control, Task("op.1", "A_W 0.1")), "the id op.1 is already used"));
		CHECK(Has(bb.Tasks(control, "T: nonsense/\n"), "\"ok\":false,\"message\":\"line 1: "));
		CHECK(Ends(bb.Tasks(control, "\n"), "\n400"));
		CHECK(Has(bb.Run(control, "task start"), "\"ok\":true"));
		CHECK(Until([&] { return Has(bb.Ask(watch, "/v1/status"), "\"last_result\":\"op.2 succeeded\""); }));
		CHECK(Has(bb.Ask(watch, "/v1/status"), "\"message\":\"from a task\""));

		std::string many;
		int count = 0;
		while (many.size() < 900 * 1024)
			many += Task("m." + std::to_string(++count), "A_W 1");
		CHECK(Has(bb.Tasks(control, many, "PUT"), std::to_string(count) + " tasks loaded"));
		CHECK(Has(bb.Ask(watch, "/v1/status"), "\"waiting\":" + std::to_string(count)));
		CHECK(Ends(bb.Tasks(control, many + many), "\n413"));
	}
	SUBCASE("files outside the config folder are out of reach, also for tasks") {
		Write(bb.folder.path + "/secret.wav", "x");
		Write(bb.folder.path + "/secret.mrst", Task("op.9", "A_W 1"));
		fs::create_symlink(bb.folder.path + "/secret.wav", bb.config + "/link.wav");
		const std::string refused = "only files in BB's config, assets or photos folder";
		for (const std::string &file :
		     {std::string("../secret.wav"), bb.folder.path + "/secret.wav", std::string("/no/such.wav"), std::string("link.wav")})
			CHECK_MESSAGE(Has(bb.Run(control, "play " + file), refused), file);
		CHECK(Has(bb.Run(control, "task load ../secret.mrst"), refused));
		CHECK(Has(bb.Run(control, "task load tasks/demo.mrst"), "3 tasks loaded"));
		CHECK_FALSE(Has(Shell(kBin + "/bb run play ../secret.wav").text, refused));

		CHECK(Has(bb.Tasks(control, Task("op.1", "A_RUN \"play ../secret.wav\""), "PUT"), "1 task loaded"));
		CHECK(Has(bb.Run(control, "task start"), "\"ok\":true"));
		CHECK(Until([&] { return Has(bb.Ask(watch, "/v1/status"), "op.1 failed: a command from the network can use only"); }));
	}
	SUBCASE("assets") {
		const std::string body = bb.folder.path + "/body", send = "-X PUT --data-binary @" + body;
		Write(body, Task("op.1", "A_W 0.1"));
		CHECK(Has(bb.Ask(control, "/v1/assets"), "\"files\":[]"));
		CHECK(Has(bb.Ask(control, "/v1/assets/tasks/a%20b%2B+%C4%81.mrst", send), "\"path\":\"tasks/a b++\xC4\x81.mrst\""));
		CHECK(Read(bb.assets + "/tasks/a b++\xC4\x81.mrst") == Read(body));
		CHECK(Has(bb.Run(control, "task load 'assets/tasks/a b++\xC4\x81.mrst'"), "1 task loaded"));
		CHECK(Ends(bb.Ask(control, "/v1/assets/tasks/a%20b%2B+%C4%81.mrst", "-X DELETE"), "\n200"));
		CHECK(Ends(bb.Ask(control, "/v1/assets/x", "-X DELETE"), "\n404"));

		CHECK(Ends(bb.Ask(watch, "/v1/assets"), "\n403"));
		CHECK(Ends(bb.Ask(watch, "/v1/assets/x", send), "\n403"));
		CHECK(Ends(bb.Ask("bb_wrong", "/v1/assets/x", send), "\n401"));
		CHECK(Ends(bb.Ask(control, "/v1/assets/x", "-X POST --data-binary @" + body), "\n405"));
		CHECK(Ends(bb.Ask(control, "/v1/assets/%2e%2e/config/commands.conf", send), "\n400"));
		CHECK(Ends(bb.Ask(control, "/v1/assets/..%2fconfig%2fcommands.conf", send), "\n400"));
		CHECK(Ends(bb.Ask(control, "/v1/assets", "-X GET --data-binary @" + body), "\n400"));
		CHECK(Has(bb.Ask(control, "/v1/assets"), "\"files\":[]"));

		// Larger than a command or a set of tasks, up to the limit.
		fs::resize_file(body, 50 * 1024 * 1024);
		CHECK(Ends(bb.Ask(control, "/v1/assets/large.wav", send), "\n200"));
		CHECK(fs::file_size(bb.assets + "/large.wav") == 50 * 1024 * 1024);
		fs::resize_file(body, 50 * 1024 * 1024 + 1);
		CHECK(Has(bb.Ask(control, "/v1/assets/larger.wav", send), "413"));
		CHECK_FALSE(fs::exists(bb.assets + "/larger.wav"));

		// A task file that a device sent can do no more than the device, also when it is loaded on the Jetson.
		Write(bb.folder.path + "/secret.wav", "x");
		Write(body, Task("op.1", "A_RUN \"play " + bb.folder.path + "/secret.wav\""));
		CHECK(Ends(bb.Ask(control, "/v1/assets/sly.mrst", send), "\n200"));
		CHECK(Shell(kBin + "/bb run task load assets/sly.mrst").status == 0);
		CHECK(Shell(kBin + "/bb run task start").status == 0);
		CHECK(Until([&] { return Has(bb.Ask(watch, "/v1/status"), "op.1 failed: a command from the network can use only"); }));
	}
	SUBCASE("a slow upload may take longer than other requests, and a broken one changes nothing") {
		const std::string pipe = "(printf ab; sleep 3; printf cd; sleep 3; printf ef) | ";
		CHECK(Ends(Shell(pipe + bb.Curl(control, "/v1/assets/slow", "-X PUT -T -")).text, "\n200"));
		CHECK(Read(bb.assets + "/slow") == "abcdef");
		Shell("printf abc | " +
		      bb.Curl(control, "/v1/assets/slow", "-X PUT -H 'Content-Length: 9' --max-time 1 --data-binary @-"));
		CHECK(Until([&] { return !fs::exists(bb.assets + "/.upload"); }));
		CHECK(Read(bb.assets + "/slow") == "abcdef");
	}
	SUBCASE("bb-sync.py sends what changed in a folder") {
		const std::string folder = bb.folder.path + "/pc", key = bb.folder.path + "/key";
		fs::create_directories(folder + "/sounds");
		Write(folder + "/sounds/sm\xC4\x93j #1%.wav", "one");
		Write(folder + "/b.mrst", "two");
		Write(folder + "/.hidden", "x");
		Write(folder + "/desktop.ini", "x");
		Write(key, control + "\r\n");
		const std::string sync = "python3 " BB_SOURCE_DIR "/network/tools/bb-sync.py " + folder + " --to localhost --port " +
		                         std::to_string(bb.port) + " --cert " + bb.network + "/bb.crt --key " + key;
		Output out = Shell(sync);
		CHECK_MESSAGE(out.status == 0, out.text);
		CHECK(Has(out.text, "2 sent, 0 deleted, 2 in the folder"));
		CHECK(Read(bb.assets + "/sounds/sm\xC4\x93j #1%.wav") == "one");
		CHECK_FALSE(fs::exists(bb.assets + "/desktop.ini"));
		CHECK(Has(Shell(sync).text, "0 sent"));
		Write(folder + "/b.mrst", "TWO");
		fs::remove_all(folder + "/sounds");
		CHECK(Has(Shell(sync).text, "1 sent, 0 deleted"));
		CHECK(Read(bb.assets + "/b.mrst") == "TWO");
		CHECK(fs::exists(bb.assets + "/sounds"));
		CHECK(Has(Shell(sync + " --delete").text, "0 sent, 1 deleted"));
		CHECK_FALSE(fs::exists(bb.assets + "/sounds"));
		fs::remove(folder + "/b.mrst");
		CHECK(Has(Shell(sync + " --delete").text, "nothing is deleted"));
		CHECK(fs::exists(bb.assets + "/b.mrst"));

		const pid_t watcher = Spawn({"/bin/sh", "-c", "exec " + sync + " --watch > /dev/null"}, bb.folder.path + "/watch.log");
		Write(folder + "/new.wav", "new");
		CHECK(Until([&] { return Read(bb.assets + "/new.wav") == "new"; }));
		End(watcher);

		fs::resize_file(folder + "/new.wav", 50 * 1024 * 1024 + 1);
		out = Shell(sync);
		CHECK(out.status == 1);
		CHECK_MESSAGE(Has(out.text, "cannot send new.wav: "), out.text);
		Write(key, watch);
		out = Shell(sync);
		CHECK(out.status == 1);
		CHECK_MESSAGE(Has(out.text, "this key may only watch"), out.text);
	}
	SUBCASE("a long command ends when the device hangs up or loses its key") {
		const auto running = [&] { return Has(bb.Ask(watch, "/v1/status"), "\"running\":[\"exec sleep\"]"); };
		Write(bb.folder.path + "/body", "exec sleep");
		const std::string start = bb.Curl(control, "/v1/run", "--data-binary @" + bb.folder.path + "/body");
		pid_t device = Spawn({"/bin/sh", "-c", "exec " + start + " > /dev/null"}, "/dev/null");
		CHECK(Until(running));
		End(device);
		CHECK(Until([&] { return !running(); }));

		std::string answer;
		std::thread other([&] { answer = Shell(start).text; });
		CHECK(Until(running));
		CHECK(Shell(kBin + "/bb key remove laptop").status == 0);
		other.join();
		CHECK(Ends(answer, "\n401"));
		CHECK_FALSE(running());
		CHECK(Ends(bb.Run(control, "status"), "\n401"));
		CHECK(Shell(kBin + "/bb key remove phone").status == 0);
		CHECK(Until([&] { return Has(Read(bb.log), "port closed"); }));
	}
	SUBCASE("without the agent") {
		End(bb.agent);
		CHECK(Ends(bb.Run(control, "status"), "\n503"));
		bb.agent = Spawn({kBin + "/bb-agent"}, "/dev/null");
		CHECK(Until([&] { return Ends(bb.Run(control, "status"), "\n200"); }));
	}
}

TEST_CASE("bb key explains wrong use") {
	Folder folder;
	setenv("BB_NETWORK", (folder.path + "/network").c_str(), 1);
	CHECK(Shell(kBin + "/bb key").status == 2);
	CHECK(Shell(kBin + "/bb key add laptop").status == 2);
	CHECK(Shell(kBin + "/bb key add laptop everything").status == 2);
	CHECK(Shell(kBin + "/bb key remove laptop").status == 1);
	CHECK(Shell(kBin + "/bb key list").text.empty());
}
