// Voice: a cue makes BB take the recent sound, have it turned into text, and do what the text says. README.md in this folder
// has the whole picture.
//
// Every cue is the world field `audio.cue`: `command` for `listen`, which a key can start too, `loud` for speech by itself,
// and later the wake word.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>

#include "VoiceConfig.h"
#include "bb/Agent.h"
#include "bb/Audio.h"
#include "bb/Devices.h"
#include "bb/Modules.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		constexpr const char *kCue = "audio.cue";
		constexpr const char *kLoud = "loud";
		constexpr double kCueAge = 2;  // s for which a condition of a task sees the cue
		constexpr double kEarly = 1;   // s that someone may speak before the cue
		constexpr double kAfter = 0.3; // s of sound after the speech
		constexpr const char *kPlay = "play";

		// Makes `audio.cue` a field that tasks can use, and turns speech into a cue when the settings want that.
		class CueProcessor : public MRS::Environment::IViewProcessor {
		  public:
			explicit CueProcessor(bool loud) : loud_(loud) {}
			std::string Name() const override { return "Cue"; }
			std::vector<std::string> Subscriptions() const override { return {kAudioView}; }
			std::vector<std::string> Provides() const override { return {kCue}; }
			void Process(const MRS::Environment::View &, MRS::Environment::Worldview &, double) override {}
			void Tick(MRS::Environment::Worldview &world, double t) override {
				world.SetMaxAge(kCue, kCueAge);
				const std::optional<double> start = world.Scalar("audio.speech_start", t);
				if (loud_ && start != last_)
					world.SetId(kCue, kLoud, t, Name());
				last_ = start;
			}

		  private:
			bool loud_;
			std::optional<double> last_;
		};

		// Without capitals and signs, for comparing: "Stop!" as "stop".
		std::string Plain(const std::string &text) {
			std::string plain;
			for (const char c : text)
				if (std::isalpha(static_cast<unsigned char>(c)))
					plain += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				else if (std::strchr(" -\t", c) && !plain.empty() && plain.back() != ' ')
					plain += ' ';
			while (!plain.empty() && plain.back() == ' ')
				plain.pop_back();
			return plain;
		}

		void ShowText(Agent &agent, const std::string &text) {
			try {
				FindDevice<DisplayNode>(agent.Head()).ShowText(text);
			} catch (const std::exception &) {
				// Without a display, the printed text is all there is.
			}
		}

		// From a cue to the end of the command that was said.
		class ListenJob : public Job {
		  public:
			ListenJob(Agent &agent, std::shared_ptr<bool> listening, VoiceConfig config, llm::Limits limits, double cue,
			          bool network)
			    : agent_(agent), listening_(std::move(listening)), config_(std::move(config)), limits_(limits), network_(network),
			      from_(cue - kEarly), deadline_(cue + config_.wait) {
				*listening_ = true;
			}
			~ListenJob() override {
				if (stage_ != Stage::RUN)
					*listening_ = false;
				else if (!ended_)
					agent_.Runner().Cancel(id_);
			}

			std::optional<Result> Poll(const Print &print) override {
				if ((stage_ == Stage::WAIT || stage_ == Stage::SPEECH) && !agent_.Runner().Running(kPlay).empty())
					return Result::Error("BB started to play sound, and does not listen to itself");
				switch (stage_) {
				case Stage::WAIT:
					return Wait();
				case Stage::SPEECH:
					return Speech();
				case Stage::TEXT:
					return Text(print);
				case Stage::RUN:
					break;
				}
				return ended_ ? result_ : std::nullopt;
			}

		  private:
			enum class Stage { WAIT, SPEECH, TEXT, RUN };

			double Now() const { return agent_.Head().Platform().Time(); }
			const MRS::Environment::Worldview &World() const { return agent_.Head().Controller().World(); }
			bool Speaking() const { return World().Bool("audio.speech", Now()).value_or(false); }

			std::optional<Result> Wait() {
				const std::optional<double> start = World().Scalar("audio.speech_start", Now());
				if (start && (*start >= from_ || Speaking())) {
					from_ = std::max(*start, from_); // someone may have been talking for long
					stage_ = Stage::SPEECH;
				} else if (Now() > deadline_)
					return Result::Error("nobody spoke; 'microphone' shows what BB hears");
				return std::nullopt;
			}

			std::optional<Result> Speech() {
				double to = from_ + config_.longest;
				if (Now() < to) {
					if (Speaking())
						return std::nullopt;
					const std::optional<double> end = World().Scalar("audio.speech_end", Now());
					to = (end && *end > from_ ? *end : Now()) + kAfter;
				}
				const Sound sound = RecentAudio(agent_.Head()).Between(from_ - config_.before, to);
				if (sound.samples.empty())
					return Result::Error("the sound is gone; [store] in audio.conf keeps too little of it");
				from_ = to;
				seconds_ = sound.End() - sound.start;
				std::string request = BackendLines(config_.services, config_.use, limits_) + "sound\t" +
				                      std::to_string(sound.rate) + "\t" + std::to_string(sound.samples.size()) + "\n";
				request.append(reinterpret_cast<const char *>(sound.samples.data()), sound.samples.size() * sizeof(std::int16_t));
				reply_ = {};
				helper_ = StartHelper(config_.services, config_.use, request);
				stage_ = Stage::TEXT;
				return std::nullopt;
			}

			std::optional<Result> Text(const Print &print) {
				const std::optional<Result> ended = helper_->Poll([this](const std::string &line) { reply_.Take(line); });
				if (!ended)
					return std::nullopt;
				helper_.reset();
				if (!ended->ok)
					return reply_.Problem(*ended, "speech service");
				if (!reply_.failed.empty())
					print(reply_.failed + "; used " + reply_.used);
				const std::string text = reply_.lines.empty() ? "" : reply_.lines[0];
				const std::string plain = Plain(text);
				// A pause after "um" ends the speech for BB, but not for whoever is still thinking.
				static const std::set<std::string> kNoWords{"", "um", "uh", "uhm", "umm", "hm", "hmm", "mm", "er", "ah"};
				if (kNoWords.count(plain) &&
				    std::none_of(text.begin(), text.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) {
					deadline_ = std::max(deadline_, Now() + config_.wait / 2);
					stage_ = Stage::WAIT;
					return std::nullopt;
				}
				std::ostringstream heard;
				heard.imbue(std::locale::classic());
				heard << "heard: " << text << "  (" << std::fixed << std::setprecision(1) << seconds_ << " s, " << reply_.used
				      << ")";
				print(heard.str());
				ShowText(agent_, text);
				return Act(plain, text, print);
			}

			std::optional<Result> Act(const std::string &plain, const std::string &text, const Print &print) {
				std::string line = "do " + text;
				if (plain == "stop") {
					// `do` and `ask` first, or they would start their next command.
					for (const char *const name : {"do", "ask", kPlay})
						for (const std::uint64_t id : agent_.Runner().Running(name))
							agent_.Runner().Cancel(id);
					if (agent_.State().task.state == TaskState::STOPPED)
						return Result::Ok();
					line = "task stop";
				} else if (plain == "pause" || plain == "resume")
					line = "task " + plain;
				else if (plain == "yes")
					line = plain;
				Request request{line, Source::VOICE};
				request.network = network_;
				stage_ = Stage::RUN;
				*listening_ = false; // the command may take long, and BB can listen again meanwhile
				// The answer can come during Run, before the id is known.
				id_ = agent_.Runner().Run(request, print, [this](const Result &result) {
					result_ = result;
					ended_ = true;
				});
				return ended_ ? result_ : std::nullopt;
			}

			Agent &agent_;
			const std::shared_ptr<bool> listening_;
			const VoiceConfig config_;
			const llm::Limits limits_;
			const bool network_;
			Stage stage_ = Stage::WAIT;
			double from_; // s; speech that ended before is not meant
			double deadline_;
			double seconds_ = 0;
			std::unique_ptr<Job> helper_;
			Reply reply_;
			std::uint64_t id_ = 0;
			bool ended_ = false;
			std::optional<Result> result_;
		};

		class VoiceModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				agent.Head().AddProcessor([loud = ReadVoiceConfig(agent).loud] { return std::make_unique<CueProcessor>(loud); });
				Command command{"listen", "", "listens, and does what is said",
				                [this, &agent](const Call &call) { return Listen(agent, call); }};
				command.quiet = true; // or the `listen` of a cue would come between a `do` and the spoken "yes"
				agent.Commands().Add(command);
			}

			void Tick(Agent &agent, double) override {
				const auto cue = agent.Head().Controller().World().Raw(kCue);
				if (!cue || !cue->valid || cue->stamp <= last_cue_)
					return;
				last_cue_ = cue->stamp;
				const std::string *const kind = std::get_if<std::string>(&cue->value);
				if (!kind || Refusal(agent))
					return;
				cue_ = *kind;
				// Nobody sees what this prints, so what needs an answer goes to the display.
				auto question = std::make_shared<std::string>();
				agent.Runner().Run(
				    "listen", Source::VOICE,
				    [question](const std::string &line) {
					    if (line.compare(0, 2, "? ") == 0)
						    *question += line + "\n";
				    },
				    [&agent, question](const Result &result) {
					    if (!result.ok || !question->empty())
						    ShowText(agent, *question + result.message);
				    });
				cue_.clear();
			}

		  private:
			// Why BB cannot listen now, or null.
			const char *Refusal(Agent &agent) const {
				if (!agent.Runner().Running(kPlay).empty())
					return "BB plays sound, and does not listen to itself; try again when it has ended";
				return *listening_ ? "BB is listening already" : nullptr;
			}

			Outcome Listen(Agent &agent, const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: listen");
				if (const char *const refusal = Refusal(agent))
					return Result::Error(refusal);
				RecentAudio(agent.Head()); // throws without a microphone
				VoiceConfig config = ReadVoiceConfig(agent);
				if (cue_ == kLoud)
					config.use.erase(
					    std::remove_if(config.use.begin(), config.use.end(),
					                   [&](const std::string &name) { return !config.services.at(name).is_private; }),
					    config.use.end());
				if (config.use.empty())
					return Result::Error("[listen] in voice.conf names no service that may be used");
				const double now = agent.Head().Platform().Time();
				if (cue_.empty()) {
					agent.Head().Controller().World().SetId(kCue, "command", now, "listen");
					last_cue_ = now;
				}
				return std::make_unique<ListenJob>(agent, listening_, std::move(config), ReadLlmConfig(agent).limits, now,
				                                   call.network);
			}

			std::string cue_; // that started the `listen` which runs now, or empty for a person's
			double last_cue_ = 0;
			const std::shared_ptr<bool> listening_ = std::make_shared<bool>(false);
		};
	} // namespace

	std::unique_ptr<Module> MakeVoiceModule() {
		return std::make_unique<VoiceModule>();
	}
} // namespace bb
