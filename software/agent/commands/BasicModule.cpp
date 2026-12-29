// show, play, exec and api. Tasks can use them too.
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

#include "CommandConfig.h"
#include "bb/Agent.h"
#include "bb/Devices.h"
#include "bb/Modules.h"
#include "bb/Process.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		// Takes "--on NAME" from the start of the arguments. Empty stands for the default device.
		std::string TakeDevice(std::vector<std::string> &args) {
			if (args.empty() || args[0] != "--on")
				return {};
			if (args.size() < 2 || args[1].empty())
				throw std::runtime_error("--on needs the name of a device; 'tree' lists them");
			const std::string name = args[1];
			args.erase(args.begin(), args.begin() + 2);
			return name;
		}

		Outcome Show(Agent &agent, const Call &call) {
			std::vector<std::string> args = call.args;
			const std::string device = TakeDevice(args);
			std::string text;
			for (const std::string &word : args)
				text += (text.empty() ? "" : " ") + word;
			// A command is one line, so a line break is typed as \n.
			for (std::size_t at = 0; (at = text.find("\\n", at)) != std::string::npos; ++at)
				text.replace(at, 2, "\n");
			std::string clean;
			for (const std::string &line : CleanLines(text))
				clean += line + "\n";
			clean.pop_back();
			FindDevice<DisplayNode>(agent.Head(), device).ShowText(clean);
			return Result::Ok();
		}

		// What `exec` and `api` print without a name.
		template <class T> Outcome List(const std::map<std::string, T> &entries, const std::string &kind, const Print &print) {
			if (entries.empty())
				return Result::Ok("no " + kind + " in commands.conf");
			std::size_t width = 0;
			for (const auto &entry : entries)
				width = std::max(width, entry.first.size());
			for (const auto &[name, entry] : entries)
				print(entry.help.empty() ? name : name + std::string(width + 2 - name.size(), ' ') + entry.help);
			return Result::Ok();
		}

		Outcome Play(Agent &agent, const Call &call) {
			std::vector<std::string> args = call.args;
			const std::string device = TakeDevice(args);
			if (args.size() != 1)
				return Result::Error("usage: play [--on SPEAKER] FILE");
			const std::string file = agent.Path(args[0], call.network);
			struct stat info;
			if (stat(file.c_str(), &info) != 0)
				return Result::Error("cannot play " + file + ": " + std::strerror(errno));
			if (!S_ISREG(info.st_mode))
				return Result::Error("cannot play " + file + ": not a file");

			const CommandConfig config = ReadCommandConfig(agent);
			const std::string name = file.substr(file.rfind('/') + 1);
			const std::size_t dot = name.rfind('.');
			std::string type = dot == std::string::npos ? "" : name.substr(dot + 1);
			for (char &c : type)
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			const auto player = config.players.find(type);
			if (player == config.players.end()) {
				std::string types;
				for (const auto &entry : config.players)
					types += (types.empty() ? "" : ", ") + entry.first;
				return Result::Error("no player for " + name + "; commands.conf has: " + types);
			}
			const std::string speaker = FindDevice<SpeakerNode>(agent.Head(), device).AlsaDevice();
			std::vector<std::string> run = player->second;
			for (std::string &word : run)
				word = word == "{file}" ? file : word == "{device}" ? speaker : word;
			return StartProcess({run});
		}

		Outcome Exec(Agent &agent, const Call &call) {
			const CommandConfig config = ReadCommandConfig(agent);
			if (call.args.empty())
				return List(config.programs, "programs", call.print);
			const auto found = config.programs.find(call.args[0]);
			if (found == config.programs.end())
				return Result::Error("no program '" + call.args[0] + "' in commands.conf; 'exec' lists them");
			const ProgramConfig &program = found->second;
			if (call.args.size() > 1 && !program.arguments)
				return Result::Error(call.args[0] + " takes no arguments; commands.conf can allow them");
			std::vector<std::string> args = program.run;
			args.insert(args.end(), call.args.begin() + 1, call.args.end());
			return StartProcess({args, program.folder, program.timeout});
		}

		std::string JsonString(const std::string &text) {
			std::string json = "\"";
			for (const char c : text) {
				if (c == '"' || c == '\\')
					json += '\\';
				if (static_cast<unsigned char>(c) < 0x20) {
					char escaped[8];
					std::snprintf(escaped, sizeof escaped, "\\u%04x", static_cast<unsigned>(c));
					json += escaped;
				} else
					json += c;
			}
			return json + '"';
		}

		// Checks a file with a key as ssh does. Its content must not get into any message.
		void CheckKeyFile(const Agent &agent, const std::string &path) {
			struct stat info;
			if (stat(path.c_str(), &info) != 0)
				throw std::runtime_error("cannot read the key file " + path + ": " + std::strerror(errno));
			if (!S_ISREG(info.st_mode))
				throw std::runtime_error("the key file " + path + " is not a file");
			if ((info.st_uid != getuid() && info.st_uid != 0) || (info.st_mode & 077) != 0)
				throw std::runtime_error("other users can read or change the key file " + path + "; use chmod 600");
			bool any = false;
			for (const std::string &line : CleanLines(agent.ReadFile(path))) {
				if (line.empty())
					continue;
				const std::size_t colon = line.find(':');
				if (colon == 0 || colon == std::string::npos || line.find_first_of(" \t") < colon)
					throw std::runtime_error("the key file " + path + " needs lines like 'Authorization: Bearer KEY'");
				any = true;
			}
			if (!any)
				throw std::runtime_error("the key file " + path + " is empty");
		}

		// curl, with its last line (see --write-out below) turned into the result.
		class ApiJob : public Job {
		  public:
			ApiJob(std::string name, std::unique_ptr<Job> curl) : name_(std::move(name)), curl_(std::move(curl)) {}

			std::optional<Result> Poll(const Print &print) override {
				const std::optional<Result> ended = curl_->Poll([&](const std::string &line) { Take(line, print); });
				if (size_ > kMaxAnswer)
					return Result::Error(name_ + " sent too much and was stopped");
				if (!ended)
					return std::nullopt;
				if (!ended->ok)
					return Result::Error(name_ + ": " + (error_.empty() ? ended->message : error_));
				if (status_.size() != 3 || status_[0] != '2')
					return Result::Error(name_ + " answered with HTTP status " + status_);
				return Result::Ok();
			}

			static constexpr const char *kStatus = "bb-http-status ";

		  private:
			static constexpr std::size_t kMaxAnswer = 1024 * 1024; // bytes; every line also goes to the client

			void Take(const std::string &line, const Print &print) {
				size_ += line.size() + 1;
				if (size_ > kMaxAnswer)
					return;
				if (line.compare(0, std::strlen(kStatus), kStatus) == 0)
					status_ = line.substr(std::strlen(kStatus));
				else if (line.compare(0, 6, "curl: ") == 0) {
					if (error_.empty()) // a second line only says where to find help
						error_ = line.substr(6);
				} else if (line.empty())
					++blank_; // only printed when more follows: --write-out starts with a line break
				else {
					for (; blank_ > 0; --blank_)
						print("");
					print(line);
				}
			}

			std::string name_;
			std::unique_ptr<Job> curl_;
			std::string status_, error_;
			std::size_t size_ = 0;
			int blank_ = 0;
		};

		Outcome Api(Agent &agent, const Call &call) {
			const CommandConfig config = ReadCommandConfig(agent);
			if (call.args.empty())
				return List(config.apis, "APIs", call.print);
			const std::string &name = call.args[0];
			const auto found = config.apis.find(name);
			if (found == config.apis.end())
				return Result::Error("no API '" + name + "' in commands.conf; 'api' lists them");
			const ApiConfig &api = found->second;

			// --disable ignores ~/.curlrc. Redirects are not followed: they would lead to an address, and could take the
			// key to one, that is not in the config.
			std::vector<std::string> args = {
			    "curl",         "--disable",   "--silent",
			    "--show-error", "--globoff",   "--proto",
			    "=http,https",  "--write-out", std::string("\n") + ApiJob::kStatus + "%{http_code}\n",
			    "--url",        api.url};
			const auto add = [&args](const std::string &option, const std::string &value) {
				args.push_back(option);
				args.push_back(value);
			};
			if (!api.key_file.empty()) {
				CheckKeyFile(agent, api.key_file);
				add("--header", "@" + api.key_file); // curl reads it, so the key is not in the process list
			}
			std::string json;
			for (std::size_t i = 1; i < call.args.size(); ++i) {
				const std::string &arg = call.args[i];
				const std::size_t equals = arg.find('=');
				const auto plain = [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-' || c == '.'; };
				if (equals == 0 || equals == std::string::npos || !std::all_of(arg.begin(), arg.begin() + equals, plain))
					return Result::Error("usage: api NAME [FIELD=VALUE ...]");
				if (api.send == ApiConfig::Send::JSON)
					json +=
					    (json.empty() ? "" : ",") + JsonString(arg.substr(0, equals)) + ":" + JsonString(arg.substr(equals + 1));
				else
					add("--data-urlencode", arg);
			}
			if (api.send == ApiConfig::Send::QUERY)
				args.push_back("--get");
			else if (api.send == ApiConfig::Send::JSON) {
				add("--header", "Content-Type: application/json");
				add("--data-raw", "{" + json + "}");
			} else if (call.args.size() == 1)
				add("--data-raw", "");
			add("--request", !api.method.empty() ? api.method : api.send == ApiConfig::Send::QUERY ? "GET" : "POST");
			// The timeout is not curl's --max-time: older versions want its decimals in the system's language, such as 0,2.
			return std::make_unique<ApiJob>(name, StartProcess({args, "", api.timeout}));
		}

		class BasicModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				const auto add = [&agent](const char *name, const char *usage, const char *help,
				                          Outcome (*run)(Agent &, const Call &)) {
					agent.Commands().Add(
					    {name, usage, help, [&agent, run](const Call &call) { return run(agent, call); }, false, true});
				};
				add("show", "[--on DISPLAY] [TEXT]", "shows text on a display, '\\n' starts a new line; without TEXT, clears it",
				    Show);
				add("play", "[--on SPEAKER] FILE", "plays an audio file", Play);
				add("exec", "[NAME] [ARGUMENT ...]", "runs a program from commands.conf; without NAME, lists them", Exec);
				add("api", "[NAME] [FIELD=VALUE ...]", "calls an API from commands.conf; without NAME, lists them", Api);
			}
		};
	} // namespace

	std::unique_ptr<Module> MakeBasicModule() {
		return std::make_unique<BasicModule>();
	}
} // namespace bb
