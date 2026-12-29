// The real programs: bb-agent, bb, and a client on the socket.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#include "bb/Client.h"

namespace {
	const std::string kBin = BB_BIN_DIR;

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

	// bb-agent in a folder of its own.
	struct AgentProcess {
		std::string folder, socket;
		pid_t pid = -1;

		AgentProcess() {
			char path[] = "/tmp/bb-test-XXXXXX";
			REQUIRE(mkdtemp(path));
			folder = path;
			socket = folder + "/agent.sock";
			setenv("BB_SOCKET", socket.c_str(), 1);
			Start();
		}
		~AgentProcess() {
			if (pid > 0)
				End(SIGKILL);
			unlink(socket.c_str());
			unlink((socket + ".lock").c_str());
			rmdir(folder.c_str());
		}
		void Start() {
			pid = fork();
			if (pid == 0) {
				execl((kBin + "/bb-agent").c_str(), "bb-agent", static_cast<char *>(nullptr));
				_exit(127);
			}
			for (int i = 0; i < 500; ++i) {
				try {
					bb::Client client(bb::Source::CLI);
					return;
				} catch (const bb::ConnectionError &) {
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				}
			}
			FAIL("the agent did not start");
		}
		int End(int signal) {
			kill(pid, signal);
			int status = 0;
			waitpid(pid, &status, 0);
			pid = -1;
			return status;
		}
	};
} // namespace

TEST_CASE("bb run reaches the agent and reports with its exit status") {
	AgentProcess agent;
	Output out = Shell(kBin + "/bb run help");
	CHECK(out.status == 0);
	CHECK(out.text.find("status raw") != std::string::npos);
	out = Shell(kBin + "/bb run nonsense 'two words'");
	CHECK(out.status == 1);
	CHECK(out.text.find("error: unknown command 'nonsense'") == 0);
	CHECK(Shell(kBin + "/bb run status").text.find("last:    nonsense \"two words\": error") != std::string::npos);
	CHECK(Shell(kBin + "/bb").status == 2);
	CHECK(Shell(kBin + "/bb run").status == 2);
	CHECK(Shell(kBin + "/bb --help").status == 0);

	CHECK(agent.End(SIGTERM) == 0);
	CHECK(access(agent.socket.c_str(), F_OK) != 0);
	CHECK(Shell(kBin + "/bb run help").status == 3);
}

TEST_CASE("the socket is private, and one agent owns it") {
	AgentProcess agent;
	struct stat info;
	REQUIRE(stat(agent.socket.c_str(), &info) == 0);
	CHECK((info.st_mode & 0777) == 0600);
	const Output second = Shell(kBin + "/bb-agent");
	CHECK(second.status == 1);
	CHECK(second.text.find("another agent is running") != std::string::npos);
	CHECK(Shell(kBin + "/bb run help").status == 0);

	agent.End(SIGKILL); // leaves its socket file behind
	CHECK(access(agent.socket.c_str(), F_OK) == 0);
	agent.Start();
	CHECK(Shell(kBin + "/bb run help").status == 0);
	agent.End(SIGTERM);

	chmod(agent.folder.c_str(), 0777);
	CHECK(Shell(kBin + "/bb-agent").status == 1);
}

TEST_CASE("a client can wait in its own loop and read the status") {
	AgentProcess agent;
	bb::Client client(bb::Source::KEYBOARD);
	CHECK_FALSE(client.Run("nonsense", {}).ok);
	client.Start("help");
	std::optional<bb::Result> result;
	int lines = 0;
	while (!result) {
		pollfd fd{client.Fd(), POLLIN, 0};
		REQUIRE(poll(&fd, 1, 5000) == 1);
		result = client.Poll([&](const std::string &) { ++lines; });
	}
	CHECK(result->ok);
	CHECK(lines >= 2);
	const bb::Status status = client.GetStatus();
	CHECK(status.last_command.line == "nonsense");
	CHECK(status.last_command.source == "keyboard");
	agent.End(SIGKILL);
	CHECK_THROWS_AS(client.GetStatus(), bb::ConnectionError);
}

TEST_CASE("requests that break the protocol are refused") {
	AgentProcess agent;
	const auto ask = [&](const std::string &request) {
		sockaddr_un address{};
		address.sun_family = AF_UNIX;
		std::strcpy(address.sun_path, agent.socket.c_str());
		const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
		REQUIRE(connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0);
		std::thread writer([&] {
			for (std::size_t sent = 0; sent < request.size();) {
				const ssize_t n = send(fd, request.data() + sent, request.size() - sent, MSG_NOSIGNAL);
				if (n <= 0)
					break;
				sent += static_cast<std::size_t>(n);
			}
		});
		std::string answer;
		char data[4096];
		while (answer.find('\n') == std::string::npos) {
			const ssize_t n = recv(fd, data, sizeof data, 0);
			if (n <= 0)
				break;
			answer.append(data, static_cast<std::size_t>(n));
		}
		writer.join();
		close(fd);
		return answer;
	};
	CHECK(ask("voice status\n") == "error a request starts with 'cli', 'keyboard' or 'network'\n");
	CHECK(ask("\n").find("error") == 0);
	CHECK(ask("cli\n") == "error no command given\n");
	CHECK(ask("cli " + std::string(70 * 1024, 'x')) == "error the command is too long\n");
	CHECK(ask("cli nonsense\ncli help\n").find("error unknown command") == 0);
	CHECK(Shell(kBin + "/bb run help").status == 0);
}
