// do: plain text that a language model turns into commands; yes: permission for those that need it.
//
// The model only proposes. Which commands it may use is in llm.conf, and this module checks each one again before it runs
// it. What the commands print goes to whoever asked, never to the model.
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unistd.h>

#include "../commands/CommandConfig.h"
#include "../face/Faces.h"
#include "LlmConfig.h"
#include "bb/Agent.h"
#include "bb/Devices.h"
#include "bb/Modules.h"
#include "bb/Process.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;
		constexpr std::size_t kMaxInput = 2000;   // bytes of text in one `do`
		constexpr std::size_t kMaxCommands = 5;   // that one text can become
		constexpr std::size_t kMaxNames = 100;    // of one kind, for the model
		constexpr std::chrono::seconds kHold{60}; // how long `yes` is possible

		// bb-llm, next to the program that runs. $BB_LLM is for the tests.
		std::string Helper() {
			if (const char *program = std::getenv("BB_LLM"); program && *program)
				return program;
			char path[4096];
			const ssize_t n = readlink("/proc/self/exe", path, sizeof path);
			const std::string self(path, n > 0 ? static_cast<std::size_t>(n) : 0);
			return self.substr(0, self.rfind('/') + 1) + "bb-llm";
		}

		// One field of a request line; llm/src/Request.h has the format.
		std::string Field(const std::string &text) {
			std::string field = CleanLine(text);
			std::replace(field.begin(), field.end(), '\t', ' ');
			return field;
		}

		std::vector<std::string> Fields(const std::string &line) {
			std::vector<std::string> fields(1);
			for (const char c : line)
				if (c == '\t')
					fields.emplace_back();
				else
					fields.back() += c;
			return fields;
		}

		std::string Lower(std::string text) {
			for (char &c : text)
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return text;
		}

		// Files with these endings in the config and assets folders, as a command takes them.
		std::vector<std::string> Files(const Agent &agent, const std::set<std::string> &endings) {
			std::vector<std::string> files;
			for (const std::string folder : {"", "assets/"}) {
				const fs::path top = agent.Path(folder.empty() ? "." : folder);
				std::error_code error;
				fs::recursive_directory_iterator it(top, error), end;
				for (; !error && it != end; it.increment(error))
					if (endings.count(Lower(it->path().extension().string())))
						files.push_back(folder + it->path().lexically_relative(top).string());
			}
			std::sort(files.begin(), files.end());
			files.erase(std::unique(files.begin(), files.end()), files.end()); // the assets folder may be in the other one
			return files;
		}

		template <class T> std::vector<std::string> Devices(Agent &agent) {
			std::vector<std::string> names;
			for (MRS::Device::DeviceNode *node : agent.Head().Robot().tree.Nodes())
				if (const auto *device = dynamic_cast<T *>(node); device && device->Available())
					names.push_back(device->LocalName());
			return names;
		}

		// "disk (free space on the SD card)"
		template <class T> std::vector<std::string> Entries(const std::map<std::string, T> &entries) {
			std::vector<std::string> names;
			for (const auto &[name, entry] : entries)
				names.push_back(entry.help.empty() ? name : name + " (" + entry.help + ")");
			return names;
		}

		std::string MakeRequest(Agent &agent, const LlmConfig &config, const std::string &text) {
			const CommandConfig settings = ReadCommandConfig(agent);
			std::string request = "text\t" + Field(text) + "\n";
			for (const auto &[name, level] : config.commands) {
				if ((name == "exec" && settings.programs.empty()) || (name == "api" && settings.apis.empty()))
					continue; // nothing to choose from
				const Command &command = agent.Commands().All().at(name);
				request += "command\t" + Field(name) + "\t" + Field(command.usage) + "\t" + Field(command.help) + "\n";
			}
			const auto add = [&](const std::string &kind, const std::string &command, const std::string &word,
			                     const std::vector<std::string> &names) {
				if (names.empty() || !config.commands.count(command))
					return;
				request += kind + "\t" + command + "\t" + word;
				for (std::size_t i = 0; i < std::min(names.size(), kMaxNames); ++i)
					request += "\t" + Field(names[i]);
				request += "\n";
			};
			std::set<std::string> audio;
			for (const auto &player : settings.players)
				audio.insert("." + player.first);
			if (config.commands.count("emote"))
				add("names", "emote", "FACE", FaceNames(agent));
			add("names", "play", "FILE", Files(agent, audio));
			add("names", "task load", "FILE", Files(agent, {".mrst"}));
			add("names", "exec", "NAME", Entries(settings.programs));
			add("names", "api", "NAME", Entries(settings.apis));
			// What is connected to BB is nobody else's business. With one device there is nothing to choose.
			if (const auto displays = Devices<DisplayNode>(agent); displays.size() > 1)
				add("private", "show", "DISPLAY", displays);
			if (const auto speakers = Devices<SpeakerNode>(agent); speakers.size() > 1)
				add("private", "play", "SPEAKER", speakers);
			for (const std::string &name : config.command_route) {
				const LlmBackend &backend = config.backends.at(name);
				const llm::Price price = backend.price.value_or(llm::Price{});
				std::ostringstream line;
				line.imbue(std::locale::classic());
				line << "backend\t" << Field(name) << "\t" << (backend.claude ? "claude" : "openai") << "\t" << Field(backend.url)
				     << "\t" << Field(backend.model) << "\t" << Field(backend.effort) << "\t" << backend.timeout << "\t"
				     << (backend.is_private ? "private" : "cloud") << "\t" << Field(backend.key_file) << "\t" << price.in << "\t"
				     << price.out << "\n";
				request += line.str();
			}
			std::ostringstream limits;
			limits.imbue(std::locale::classic());
			limits << "limits\t" << config.limits.day << "\t" << config.limits.month << "\t" << config.limits.minute << "\n";
			request += limits.str();
			return request;
		}

		// Commands that wait for `yes`.
		struct Held {
			std::vector<std::string> lines;
			bool network = false;
			std::uint64_t count = 0; // CommandRunner::Count when they were held
			Clock::time_point until;
		};
		using HeldBySource = std::map<Source, Held>;

		// Runs command lines one after another, until one fails.
		class Series : public Job {
		  public:
			Series(Agent &agent, std::vector<std::string> lines, bool network)
			    : agent_(agent), lines_(std::move(lines)), network_(network) {}
			~Series() override {
				if (!ended_)
					agent_.Runner().Cancel(id_);
			}

			std::optional<Result> Poll(const Print &print) override {
				while (ended_) {
					if (result_ && !result_->ok)
						return Result::Error(lines_[next_ - 1] + ": " + result_->message);
					if (result_ && !result_->message.empty())
						print(result_->message);
					result_.reset();
					if (next_ == lines_.size())
						return Result::Ok();
					Request request{lines_[next_++], Source::LLM};
					request.network = network_;
					print("> " + request.line);
					ended_ = false;
					// The answer can come during Run, before the id is known.
					id_ = agent_.Runner().Run(request, print, [this](const Result &result) {
						result_ = result;
						ended_ = true;
					});
				}
				return std::nullopt;
			}

		  private:
			Agent &agent_;
			std::vector<std::string> lines_;
			bool network_;
			std::size_t next_ = 0;
			std::uint64_t id_ = 0;
			bool ended_ = true;
			std::optional<Result> result_;
		};

		// Asks the model, then runs what it proposes or holds it for `yes`.
		class DoJob : public Job {
		  public:
			DoJob(Agent &agent, HeldBySource &held, LlmConfig config, Source source, bool network)
			    : agent_(agent), held_(held), config_(std::move(config)), source_(source), network_(network) {}

			void Ask(const std::string &text) {
				double timeout = 5;
				for (const std::string &name : config_.command_route)
					timeout += config_.backends.at(name).timeout + 5;
				helper_ = StartProcess({{Helper()}, "", timeout, MakeRequest(agent_, config_, text)});
			}
			void Use(std::vector<std::string> lines) {
				kind_ = "commands";
				lines_ = std::move(lines);
			}

			std::optional<Result> Poll(const Print &print) override {
				if (helper_) {
					const std::optional<Result> ended = helper_->Poll([this](const std::string &line) { Take(line); });
					if (!ended)
						return std::nullopt;
					helper_.reset();
					if (!ended->ok)
						return Result::Error(!failed_.empty() ? "no language model answered: " + failed_
						                                      : "bb-llm failed: " + (other_.empty() ? ended->message : other_));
				}
				if (!series_) {
					if (!failed_.empty()) {
						print(failed_ + "; used " + used_);
						failed_.clear();
					}
					if (const std::optional<Result> result = Decide(print))
						return result;
				}
				return series_->Poll(print);
			}

		  private:
			void Take(const std::string &line) {
				const std::vector<std::string> fields = Fields(line);
				if (fields[0] == "failed" && fields.size() == 3)
					failed_ += (failed_.empty() ? "" : "; ") + fields[1] + ": " + fields[2];
				else if (fields[0] == "kind" && fields.size() == 2)
					kind_ = fields[1];
				else if (fields[0] == "run" && fields.size() == 2)
					lines_.push_back(fields[1]);
				else if (fields[0] == "used" && fields.size() == 5)
					used_ = fields[1];
				else if (other_.empty())
					other_ = line;
			}

			std::optional<Result> Decide(const Print &print) {
				if (kind_ == "question")
					return Result::Error("that is a question, not a command; BB cannot answer questions yet");
				if (kind_ != "commands")
					return Result::Error("not sure what to do; nothing was run. 'help' lists what BB can do");
				if (lines_.empty() || lines_.size() > kMaxCommands)
					return Result::Error("the language model gave no usable answer; nothing was run");
				bool ask = false;
				for (const std::string &line : lines_) {
					std::vector<std::string> args;
					const Command *command = agent_.Commands().Find(SplitWords(line), args);
					const auto level = command ? config_.commands.find(command->name) : config_.commands.end();
					if (level == config_.commands.end())
						return Result::Error("a language model may not run '" + line + "'; nothing was run");
					ask |= level->second == LlmConfig::Level::ASK;
				}
				if (!ask) {
					series_ = std::make_unique<Series>(agent_, lines_, network_);
					return std::nullopt;
				}
				for (const std::string &line : lines_)
					print("? " + line);
				held_[source_] = {lines_, network_, agent_.Runner().Count(source_), Clock::now() + kHold};
				return Result::Ok("nothing has run yet; 'yes' within " + std::to_string(kHold.count()) + " s runs " +
				                  (lines_.size() == 1 ? "it" : "them"));
			}

			Agent &agent_;
			HeldBySource &held_;
			const LlmConfig config_;
			const Source source_;
			const bool network_;
			std::unique_ptr<Job> helper_;
			std::unique_ptr<Series> series_;
			std::string kind_, used_, failed_, other_;
			std::vector<std::string> lines_;
		};

		class LlmModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				Command command{"do", "TEXT", "does what a text in plain words asks for, with a language model",
				                [this, &agent](const Call &call) { return Do(agent, call); }};
				command.free_text = true;
				agent.Commands().Add(command);
				agent.Commands().Add({"yes", "", "runs what the last 'do' asked permission for",
				                      [this, &agent](const Call &call) { return Yes(agent, call); }});
				agent.Commands().Add({"llm usage", "", "shows what the language models were used for today and this month",
				                      [&agent](const Call &call) { return ShowUsage(agent, call); }, true});
			}

		  private:
			static std::string Dollars(double amount, int digits) {
				std::ostringstream text;
				text.imbue(std::locale::classic());
				text << "$" << std::fixed << std::setprecision(digits) << amount;
				return text.str();
			}

			static Outcome ShowUsage(Agent &agent, const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: llm usage");
				const LlmConfig config = ReadLlmConfig(agent);
				std::map<std::string, llm::Usage> usage = llm::ReadUsage(llm::UsageFolder(), std::time(nullptr));
				for (const auto &entry : config.backends)
					usage[entry.first]; // also those not used yet
				for (const auto &[name, used] : usage) {
					const auto backend = config.backends.find(name);
					const llm::Price price =
					    backend == config.backends.end() ? llm::Price{} : backend->second.price.value_or(llm::Price{});
					const bool paid = price.in > 0 || price.out > 0 || used.month.cost > 0;
					call.print(name + (paid ? "" : "  (free)"));
					const auto line = [&](const char *when, const llm::Amount &amount, double limit) {
						std::string text = std::string("  ") + when + std::to_string(amount.requests) + " requests, " +
						                   std::to_string(amount.tokens_in) + " tokens in, " + std::to_string(amount.tokens_out) +
						                   " out";
						if (paid)
							text += ", " + Dollars(amount.cost / 1e9, 4) + " of " + Dollars(limit, 2);
						call.print(text);
					};
					line("today:      ", used.day, config.limits.day);
					line("this month: ", used.month, config.limits.month);
				}
				return Result::Ok("costs are estimates; the provider's page has the exact ones");
			}

			Outcome Do(Agent &agent, const Call &call) {
				std::string text;
				for (const std::string &word : call.args)
					text += (text.empty() ? "" : " ") + word;
				if (text.find_first_not_of(" \t") == std::string::npos)
					return Result::Error("usage: do TEXT, for example: do say hello on the display");
				if (text.size() > kMaxInput)
					return Result::Error("the text is longer than " + std::to_string(kMaxInput) + " characters");
				held_.erase(call.source);
				LlmConfig config = ReadLlmConfig(agent);
				const std::string exact = ExactCommand(agent, config, text);
				auto job = std::make_unique<DoJob>(agent, held_, std::move(config), call.source, call.network);
				if (exact.empty())
					job->Ask(text);
				else
					job->Use({exact});
				return job;
			}

			Outcome Yes(Agent &agent, const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: yes");
				const auto found = held_.find(call.source);
				if (found == held_.end())
					return Result::Error("nothing is waiting for a yes");
				const Held held = std::move(found->second);
				held_.erase(found);
				// This `yes` is itself one more. Anything else in between, and it may be meant for that.
				if (Clock::now() > held.until || agent.Runner().Count(call.source) != held.count + 1)
					return Result::Error("too late for a yes: it has to be the next command, within " +
					                     std::to_string(kHold.count()) + " s; nothing was run");
				return std::make_unique<Series>(agent, held.lines, held.network || call.network);
			}

			// A text that is just the name of a command needs no model, for example "Task start." Empty for any other.
			static std::string ExactCommand(Agent &agent, const LlmConfig &config, const std::string &text) {
				std::string plain = Lower(text);
				while (!plain.empty() && std::string(" \t.!").find(plain.back()) != std::string::npos)
					plain.pop_back();
				plain.erase(0, std::min(plain.find_first_not_of(" \t"), plain.size()));
				if (!config.commands.count(plain))
					return "";
				// Without what is in [ ], nothing may be left of its usage.
				int depth = 0;
				for (const char c : agent.Commands().All().at(plain).usage) {
					depth += c == '[' ? 1 : c == ']' ? -1 : 0;
					if (depth == 0 && c != ']' && c != ' ')
						return "";
				}
				return plain;
			}

			HeldBySource held_;
		};
	} // namespace

	std::unique_ptr<Module> MakeLlmModule() {
		return std::make_unique<LlmModule>();
	}
} // namespace bb
