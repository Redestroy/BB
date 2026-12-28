// bb: the command line of BB. `bb run CMD ...` sends a command to the agent and prints the answer.
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

#include "bb/Client.h"
#include "bb/Text.h"

namespace {
	const char *const kUsage = "usage: bb run COMMAND [ARGUMENT ...]\n"
	                           "\n"
	                           "Sends a command to the BB agent and waits until it ends. Ctrl-C cancels it.\n"
	                           "'bb run help' lists the commands.\n"
	                           "\n"
	                           "exit status: 0 done, 1 the command failed, 2 wrong usage, 3 no connection to the agent\n";
}

int main(int argc, char **argv) {
	const std::vector<std::string> args(argv + 1, argv + argc);
	if (args.size() == 1 && (args[0] == "help" || args[0] == "--help" || args[0] == "-h")) {
		std::fputs(kUsage, stdout);
		return 0;
	}
	if (args.size() < 2 || args[0] != "run") {
		std::fputs(kUsage, stderr);
		return 2;
	}
	try {
		bb::Client client(bb::Source::CLI);
		const bb::Result result = client.Run(bb::JoinWords({args.begin() + 1, args.end()}), [](const std::string &line) {
			std::puts(line.c_str());
			std::fflush(stdout);
		});
		if (!result.ok) {
			std::fprintf(stderr, "error: %s\n", result.message.c_str());
			return 1;
		}
		if (!result.message.empty())
			std::puts(result.message.c_str());
		return 0;
	} catch (const bb::ConnectionError &e) {
		std::fprintf(stderr, "bb: %s\nIs bb-agent running?\n", e.what());
		return 3;
	} catch (const std::exception &e) {
		std::fprintf(stderr, "bb: %s\n", e.what());
		return 2;
	}
}
