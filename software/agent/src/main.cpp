// bb-agent: the background process of BB. Runs in the foreground of whatever starts it, and logs to stderr.
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <unistd.h>

#include "bb/Agent.h"
#include "bb/Modules.h"
#include "bb/SocketServer.h"

namespace {
	const char *const kUsage = "usage: bb-agent [--config FOLDER] [--socket PATH]\n"
	                           "\n"
	                           "  --config FOLDER  BB's configuration; else $BB_CONFIG, else ../share/bb from the program\n"
	                           "  --socket PATH    the local socket; else $BB_SOCKET, else /tmp/bb-<uid>/agent.sock\n";

	volatile std::sig_atomic_t stop = 0;
	void OnSignal(int) {
		stop = 1;
	}

	std::string DefaultConfig() {
		if (const char *folder = std::getenv("BB_CONFIG"); folder && *folder)
			return folder;
		char path[4096];
		const ssize_t n = readlink("/proc/self/exe", path, sizeof path);
		std::string program(path, n > 0 ? static_cast<std::size_t>(n) : 0);
		program.erase(program.rfind('/') + 1);
		return program + "../share/bb";
	}
} // namespace

int main(int argc, char **argv) {
	std::string config, socket;
	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		if (arg == "--help" || arg == "-h") {
			std::fputs(kUsage, stdout);
			return 0;
		}
		std::string *const value = arg == "--config" ? &config : arg == "--socket" ? &socket : nullptr;
		if (!value || i + 1 == argc) {
			std::fputs(kUsage, stderr);
			return 2;
		}
		*value = argv[++i];
	}
	if (config.empty())
		config = DefaultConfig();
	if (socket.empty())
		socket = bb::DefaultSocketPath();

	struct sigaction action {};
	action.sa_handler = OnSignal;
	sigaction(SIGINT, &action, nullptr);
	sigaction(SIGTERM, &action, nullptr);
	std::signal(SIGPIPE, SIG_IGN);

	try {
		bb::Agent agent(config, bb::MakeModules());
		bb::SocketServer server(socket, agent.Runner());
		std::fprintf(stderr, "bb-agent: ready on %s\n", socket.c_str());
		const auto &clock = agent.Head().Platform();
		constexpr double kPeriod = 0.05; // s
		double next = clock.Time();
		while (!stop) {
			const double now = clock.Time();
			if (now >= next) {
				agent.Tick();
				next += kPeriod;
				if (next < now)
					next = now + kPeriod; // late: skip the missed ticks
			}
			const double left = next - clock.Time();
			server.Poll(left > 0 ? static_cast<int>(left * 1000) + 1 : 0);
		}
		std::fprintf(stderr, "bb-agent: stopping\n");
		return 0;
	} catch (const std::exception &e) {
		std::fprintf(stderr, "bb-agent: %s\n", e.what());
		return 1;
	}
}
