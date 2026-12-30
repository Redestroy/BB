// Sound: the virtual microphone, the processors of V_AUD views, and hear.
#include <filesystem>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

#include "Processors.h"
#include "VirtualMicrophone.h"
#include "bb/Agent.h"
#include "bb/ConfigFile.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		constexpr const char *kVirtualType = "microphone.file"; // in bb.mrsd

		struct AudioConfig {
			SpeechSettings speech;
			double seconds = 30;
		};

		// Always with a point, whatever the system's language.
		double Number(const std::string &value, double least, double most) {
			std::istringstream text(value);
			text.imbue(std::locale::classic());
			double number = 0;
			if (!(text >> number) || !(text >> std::ws).eof() || !(number >= least && number <= most)) {
				std::ostringstream expected;
				expected.imbue(std::locale::classic());
				expected << "expected a number from " << least << " to " << most;
				throw std::runtime_error(expected.str());
			}
			return number;
		}

		AudioConfig ReadAudioConfig(const Agent &agent) {
			AudioConfig config;
			if (!std::filesystem::exists(agent.Path("audio.conf"))) // a config folder from before there was sound
				return config;
			ReadConfigFile(agent, "audio.conf", [&config](const std::string &header) -> SetValue {
				if (header == "store")
					return [&config](const std::string &key, const std::string &value) {
						if (key != "seconds")
							throw std::runtime_error("unknown setting '" + key + "'");
						config.seconds = Number(value, 5, 300);
					};
				if (header == "speech")
					return [&config](const std::string &key, const std::string &value) {
						if (key == "above")
							config.speech.above = Number(value, 1, 60);
						else if (key == "quietest")
							config.speech.quietest = Number(value, -90, 0);
						else if (key == "silence")
							config.speech.silence = Number(value, 0.1, 10);
						else
							throw std::runtime_error("unknown setting '" + key + "'");
					};
				throw std::runtime_error("unknown section [" + header + "]");
			});
			return config;
		}

		std::string Seconds(double t) {
			std::ostringstream text;
			text.imbue(std::locale::classic());
			text << std::fixed << std::setprecision(1) << t << " s";
			return text.str();
		}

		// Until the file has been heard. Prints where the speech is.
		class HearJob : public Job {
		  public:
			HearJob(Agent &agent, std::shared_ptr<Playback> playback, double seconds)
			    : agent_(agent), playback_(std::move(playback)), deadline_(Now() + seconds + 10), last_end_(SpeechEnd()) {}
			~HearJob() override {
				if (!done_)
					playback_->Stop();
			}

			std::optional<Result> Poll(const Print &print) override {
				const auto start = playback_->StartTime();
				if (const auto end = SpeechEnd(); start && end && end != last_end_) {
					last_end_ = end;
					const double from = World().Scalar("audio.speech_start", Now()).value_or(*start);
					print("speech from " + Seconds(from - *start) + " to " + Seconds(*end - *start));
					++count_;
				}
				if (playback_->Playing()) {
					if (Now() <= deadline_)
						return std::nullopt;
					return Result::Error("the virtual microphone does not work");
				}
				if (World().Bool("audio.speech", Now()).value_or(false))
					return std::nullopt; // until the silence after it is long enough
				done_ = true;
				return Result::Ok(count_ == 0 ? "no speech in it" : "");
			}

		  private:
			const MRS::Environment::Worldview &World() const { return agent_.Head().Controller().World(); }
			double Now() const { return agent_.Head().Platform().Time(); }
			std::optional<double> SpeechEnd() const { return World().Scalar("audio.speech_end", Now()); }

			Agent &agent_;
			std::shared_ptr<Playback> playback_;
			double deadline_;
			std::optional<double> last_end_;
			int count_ = 0;
			bool done_ = false;
		};

		class AudioModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				const AudioConfig config = ReadAudioConfig(agent);
				const auto store = std::make_shared<AudioStore>(config.seconds);
				HeadNode &head = agent.Head();
				head.Devices().Add(kVirtualType, [this] { return std::make_unique<VirtualMicrophoneNode>(playback_); });
				head.AddProcessor([store] { return std::make_unique<StoreProcessor>(store); });
				head.AddProcessor([speech = config.speech] { return std::make_unique<SpeechProcessor>(speech); });
				agent.Commands().Add({"hear", "FILE", "plays a wav file to BB's virtual microphone, as if someone spoke",
				                      [this, &agent](const Call &call) { return Hear(agent, call); }});
			}

		  private:
			Outcome Hear(Agent &agent, const Call &call) {
				if (call.args.size() != 1)
					return Result::Error("usage: hear FILE");
				if (playback_->Playing())
					return Result::Error("the virtual microphone is still hearing another file");
				bool found = false;
				for (const MRS::Device::DeviceNode *node : agent.Head().Robot().tree.Nodes())
					found |= node->TypeKey() == kVirtualType;
				if (!found)
					return Result::Error(std::string("bb.mrsd has no microphone of the type ") + kVirtualType);
				auto file = std::make_unique<WavReader>(agent.Path(call.args[0], call.network));
				const double seconds = file->Seconds();
				playback_->Start(std::move(file));
				return std::make_unique<HearJob>(agent, playback_, seconds);
			}

			std::shared_ptr<Playback> playback_ = std::make_shared<Playback>();
		};
	} // namespace

	std::unique_ptr<Module> MakeAudioModule() {
		return std::make_unique<AudioModule>();
	}
} // namespace bb
