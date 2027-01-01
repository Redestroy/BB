// bb-display: BB's face and command line on a screen. A client of the agent, which goes on without it.
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <exception>
#include <fstream>
#include <map>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <string>

#include "AgentLink.h"
#include "Face.h"
#include "Keyboard.h"
#include "Settings.h"
#include "Ui.h"
#include "bb/Config.h"
#include "bb/display/PixelDisplay.h"

namespace {
	const char *const kUsage = "usage: bb-display [--config FOLDER] [--socket PATH] [--screen SCREEN]\n"
	                           "\n"
	                           "Shows BB's face, and takes commands from the keyboard. Ctrl-Q ends it.\n"
	                           "\n"
	                           "  --config FOLDER  BB's configuration; else $BB_CONFIG, else ../share/bb from the program\n"
	                           "  --socket PATH    the agent's socket; else $BB_SOCKET, else /tmp/bb-<uid>/agent.sock\n"
	                           "  --screen SCREEN  instead of the one in display.conf, for example 'file /tmp/bb.ppm 800x480'\n";

	volatile std::sig_atomic_t stop = 0;
	void OnSignal(int) {
		stop = 1;
	}

	// False when the file cannot be read.
	bool ReadFile(const std::string &path, std::string &text) {
		std::ifstream in(path, std::ios::binary);
		std::ostringstream all;
		if (!in || !(all << in.rdbuf()))
			return false;
		text = all.str();
		return true;
	}

	double Now() {
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	void Run(const std::string &config, const std::string &socket, const std::string &screen) {
		using namespace bb::display;
		Settings settings;
		std::string text;
		if (!ReadFile(config + "/display.conf", text))
			throw std::runtime_error("cannot read " + config + "/display.conf");
		settings.Read(text, "display.conf");
		if (ReadFile(config + "/display.local.conf", text))
			settings.Read(text, "display.local.conf");
		if (!screen.empty())
			settings.screen = screen;
		if (!ReadFile(config + "/face.txt", text))
			throw std::runtime_error("cannot read " + config + "/face.txt");
		Face face(text, settings.color, settings.display.background);
		for (const auto &[command, expression] : settings.faces)
			if (!face.Has(expression))
				throw std::runtime_error("display.conf: no expression '" + expression + "' in face.txt for " + command);

		Terminal terminal;
		PixelDisplay display(OpenScreen(settings.screen), settings.display);
		Ui ui(settings, std::move(face));

		AgentLink agent(socket);
		std::map<int, std::string> commands; // that run
		int last = 0;
		double now = Now();
		agent.on_status = [&](const bb::Status &status) { ui.SetStatus(status, now); };
		agent.on_picture = [&](const bb::ShownPicture &picture) { ui.ShowPicture(picture, now); };
		agent.on_answer = [&](const std::string &query, const std::vector<std::string> &lines, const bb::Result &result) {
			ui.Answer(query, lines, result);
		};
		agent.on_lost = [&] { ui.SetLost(); };
		agent.on_output = [&](int id, const std::string &line) { ui.Output(line, id == last, now); };
		agent.on_result = [&](int id, const bb::Result &result) {
			ui.Ended(commands[id], result, id == last);
			commands.erase(id);
		};

		constexpr double kFrameTime = 0.05, kKeyboardTime = 2; // s
		double next_keyboard = 0;
		while (!stop) {
			now = Now();
			if (now >= next_keyboard) {
				text.clear();
				ReadFile("/proc/bus/input/devices", text);
				ui.SetKeyboard(terminal.Fd() >= 0 && (terminal.Remote() || HasKeyboard(text)));
				next_keyboard = now + kKeyboardTime;
			}
			for (const Key &key : terminal.Read()) {
				const Ui::Action action = ui.Press(key);
				if (action.kind == Ui::Action::Kind::QUIT)
					return;
				if (action.kind == Ui::Action::Kind::CANCEL)
					agent.CancelLast();
				if (action.kind == Ui::Action::Kind::RUN) {
					last = agent.Run(action.line);
					commands[last] = action.line;
				}
			}
			agent.Watch(ui.Query(now));
			agent.Poll(now);
			ui.Draw(display, now);
			display.Show();

			// A key is answered at once; everything else is in time with the next frame.
			pollfd key{terminal.Fd(), POLLIN, 0};
			poll(&key, 1, std::max(1, static_cast<int>((now + kFrameTime - Now()) * 1000)));
		}
	}
} // namespace

int main(int argc, char **argv) {
	std::string config, socket, screen;
	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		if (arg == "--help" || arg == "-h") {
			std::fputs(kUsage, stdout);
			return 0;
		}
		std::string *const value = arg == "--config"   ? &config
		                           : arg == "--socket" ? &socket
		                           : arg == "--screen" ? &screen
		                                               : nullptr;
		if (!value || i + 1 == argc) {
			std::fputs(kUsage, stderr);
			return 2;
		}
		*value = argv[++i];
	}

	// The screen and the terminal have to be put back, also when the program is told to end.
	struct sigaction action {};
	action.sa_handler = OnSignal;
	for (const int signal : {SIGINT, SIGTERM, SIGHUP})
		sigaction(signal, &action, nullptr);
	std::signal(SIGPIPE, SIG_IGN);

	try {
		Run(config.empty() ? bb::DefaultConfigFolder() : config, socket.empty() ? bb::DefaultSocketPath() : socket, screen);
		return 0;
	} catch (const std::exception &e) {
		std::fprintf(stderr, "bb-display: %s\n", e.what());
		return 1;
	}
}
