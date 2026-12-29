// bb-network: takes commands from devices on the local network. A program of its own, so that the agent has no network
// port and a fault here cannot stop it. Logs to stderr.
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <thread>

#include "Server.h"
#include "bb/Config.h"

namespace {
	const char *const kUsage = "usage: bb-network [--port PORT] [--socket PATH]\n"
	                           "\n"
	                           "Opens the port as soon as there is a key; 'bb key add' makes one.\n"
	                           "\n"
	                           "  --port PORT    the port for HTTPS; else 8443\n"
	                           "  --socket PATH  the agent's socket; else $BB_SOCKET, else /tmp/bb-<uid>/agent.sock\n"
	                           "\n"
	                           "Keys and the certificate are in $BB_NETWORK, else ~/.config/bb/network. Files that\n"
	                           "devices send go to $BB_ASSETS, else ~/bb-assets.\n";

	volatile std::sig_atomic_t stop = 0;
	void OnSignal(int) {
		stop = 1;
	}

	void Sleep(int seconds) {
		for (int i = 0; i < seconds * 10 && !stop; ++i)
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}

	void Serve(const bb::KeyStore &keys, const std::string &folder, int port, const std::string &socket) {
		const bb::CertificateAuthority authority(folder);
		auto addresses = bb::LocalAddresses();
		bb::ApiServer server(keys, authority.Issue(addresses), port, socket, bb::DefaultAssetsFolder());
		std::fprintf(stderr, "bb-network: open on port %d\n", server.Port());
		while (!stop && !keys.All().empty()) {
			Sleep(1);
			server.Tick();
			const auto now = bb::LocalAddresses();
			if (now != addresses) {
				addresses = now;
				server.SetCertificate(authority.Issue(addresses));
			}
		}
		std::fprintf(stderr, "bb-network: port closed\n");
	}
} // namespace

int main(int argc, char **argv) {
	int port = 8443;
	std::string socket = bb::DefaultSocketPath();
	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		if (arg == "--help" || arg == "-h") {
			std::fputs(kUsage, stdout);
			return 0;
		}
		const bool more = i + 1 < argc;
		if (more && arg == "--socket") {
			socket = argv[++i];
		} else if (more && arg == "--port") {
			char *end = nullptr;
			const long value = std::strtol(argv[++i], &end, 10);
			if (*end != '\0' || value < 1 || value > 65535) {
				std::fprintf(stderr, "bb-network: %s is not a port\n", argv[i]);
				return 2;
			}
			port = static_cast<int>(value);
		} else {
			std::fputs(kUsage, stderr);
			return 2;
		}
	}

	struct sigaction action {};
	action.sa_handler = OnSignal;
	sigaction(SIGINT, &action, nullptr);
	sigaction(SIGTERM, &action, nullptr);
	std::signal(SIGPIPE, SIG_IGN);

	std::string last;
	const auto say = [&last](const std::string &text) { // once, not every time it is tried again
		if (text != last)
			std::fprintf(stderr, "bb-network: %s\n", text.c_str());
		last = text;
	};
	while (!stop) {
		try {
			const std::string folder = bb::DefaultNetworkFolder();
			const bb::KeyStore keys(folder);
			if (keys.All().empty()) {
				say("no keys, so no port is open; 'bb key add' makes one");
				Sleep(1);
				continue;
			}
			last.clear();
			Serve(keys, folder, port, socket);
		} catch (const std::exception &e) {
			say(e.what());
			Sleep(5);
		}
	}
	return 0;
}
