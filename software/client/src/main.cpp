// bb: the command line of BB. `bb run CMD ...` sends a command to the agent and prints the answer; `bb key ...` manages
// the keys of devices that use BB over the network.
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

#include "Keys.h"
#include "bb/Client.h"
#include "bb/Text.h"

namespace {
	const char *const kUsage = "usage: bb run COMMAND [ARGUMENT ...]\n"
	                           "       bb key add NAME watch|control | list | remove NAME\n"
	                           "\n"
	                           "Sends a command to the BB agent and waits until it ends. Ctrl-C cancels it.\n"
	                           "'bb run help' lists the commands.\n"
	                           "\n"
	                           "'bb key' manages the keys for using BB over the network, one for each device. 'watch' may only\n"
	                           "read what BB is doing, 'control' may run every command and send tasks.\n"
	                           "\n"
	                           "exit status: 0 done, 1 the command failed, 2 wrong usage, 3 no connection to the agent\n";

	int Usage() {
		std::fputs(kUsage, stderr);
		return 2;
	}

	int KeyCommand(const std::vector<std::string> &args) {
		const std::string what = args.empty() ? "" : args[0];
		try {
			const std::string folder = bb::DefaultNetworkFolder();
			bb::KeyStore keys(folder);
			if (what == "add" && args.size() == 3 && (args[2] == "watch" || args[2] == "control")) {
				const std::string key = keys.Add(args[1], args[2] == "control" ? bb::Level::CONTROL : bb::Level::WATCH);
				std::printf("%s\n", key.c_str());
				std::fprintf(stderr,
				             "\nThis is the key of '%s'. It is not shown again.\n"
				             "The device also needs a copy of %s/bb.crt,\n"
				             "which bb-network makes when it first opens its port.\n",
				             args[1].c_str(), folder.c_str());
			} else if (what == "list" && args.size() == 1) {
				for (const bb::Key &key : keys.All())
					std::printf("%s  %s\n", key.name.c_str(), Name(key.level));
			} else if (what == "remove" && args.size() == 2) {
				if (!keys.Remove(args[1])) {
					std::fprintf(stderr, "error: there is no key '%s'\n", args[1].c_str());
					return 1;
				}
			} else
				return Usage();
			return 0;
		} catch (const std::exception &e) {
			std::fprintf(stderr, "error: %s\n", e.what());
			return 1;
		}
	}
} // namespace

int main(int argc, char **argv) {
	const std::vector<std::string> args(argv + 1, argv + argc);
	if (args.size() == 1 && (args[0] == "help" || args[0] == "--help" || args[0] == "-h")) {
		std::fputs(kUsage, stdout);
		return 0;
	}
	if (!args.empty() && args[0] == "key")
		return KeyCommand({args.begin() + 1, args.end()});
	if (args.size() < 2 || args[0] != "run")
		return Usage();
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
