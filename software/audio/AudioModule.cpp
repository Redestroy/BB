// Sound: the microphones, the processors of V_AUD views, hear and microphone.
#include <filesystem>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

#include "AlsaMicrophone.h"
#include "Processors.h"
#include "VirtualMicrophone.h"
#include "bb/Agent.h"
#include "bb/ConfigFile.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		constexpr const char *kVirtualType = "microphone.file"; // in bb.mrsd
		constexpr const char *kLinuxType = "microphone.linux";  // from the port scan

		struct AudioConfig {
			SpeechSettings speech;
			double seconds = 30;
			std::string use = "auto"; // a name in the tree, or `none`
			int rate = 48000;
			int volume = -1; // percent, or as it is
		};

		AudioConfig ReadAudioConfig(const Agent &agent) {
			AudioConfig config;
			for (const std::string file : {"audio.conf", "audio.local.conf"}) {
				if (!std::filesystem::exists(agent.Path(file))) // or a config folder from before there was sound
					continue;
				ReadConfigFile(agent, file, [&config](const std::string &header) -> SetValue {
					if (header == "microphone")
						return [&config](const std::string &key, const std::string &value) {
							if (key == "use")
								config.use = value;
							else if (key == "volume")
								config.volume = static_cast<int>(ReadNumber(value, 0, 100));
							else if (key == "rate")
								config.rate = static_cast<int>(ReadNumber(value, 8000, 96000));
							else
								throw std::runtime_error("unknown setting '" + key + "'");
						};
					if (header == "store")
						return [&config](const std::string &key, const std::string &value) {
							if (key != "seconds")
								throw std::runtime_error("unknown setting '" + key + "'");
							config.seconds = ReadNumber(value, 5, 300);
						};
					if (header == "speech")
						return [&config](const std::string &key, const std::string &value) {
							if (key == "above")
								config.speech.above = ReadNumber(value, 1, 60);
							else if (key == "quietest")
								config.speech.quietest = ReadNumber(value, -90, 0);
							else if (key == "silence")
								config.speech.silence = ReadNumber(value, 0.1, 10);
							else
								throw std::runtime_error("unknown setting '" + key + "'");
						};
					throw std::runtime_error("unknown section [" + header + "]");
				});
			}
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
				use_ = config.use;
				const auto store = std::make_shared<AudioStore>(config.seconds);
				HeadNode &head = agent.Head();
				head.Devices().Add(kVirtualType, [this] { return std::make_unique<VirtualMicrophoneNode>(playback_); });
				head.Devices().Add(kLinuxType, [this, config] {
					return std::make_unique<AlsaMicrophoneNode>(config.rate, config.volume, playback_);
				});
				head.AddProcessor([store] { return std::make_unique<StoreProcessor>(store); });
				head.AddProcessor([speech = config.speech] { return std::make_unique<SpeechProcessor>(speech); });
				agent.Commands().Add({"hear", "FILE", "plays a wav file to BB's virtual microphone, as if someone spoke",
				                      [this, &agent](const Call &call) { return Hear(agent, call); }});
				agent.Commands().Add({"microphone", "", "shows which microphone BB listens to, and how loud it is",
				                      [this, &agent](const Call &call) { return Show(agent, call); }, true});
			}

			void OnHeadRebuilt(Agent &agent) override {
				AlsaMicrophoneNode *chosen = nullptr;
				for (AlsaMicrophoneNode *node : Microphones(agent))
					if (use_ == "auto" ? node->Available() && (!chosen || (node->IsDefault() && !chosen->IsDefault()))
					                   : node->LocalName() == use_)
						chosen = node;
				if (chosen)
					chosen->Open();
			}

		  private:
			static std::vector<AlsaMicrophoneNode *> Microphones(Agent &agent) {
				std::vector<AlsaMicrophoneNode *> found;
				for (MRS::Device::DeviceNode *node : agent.Head().Robot().tree.Nodes())
					if (auto *microphone = dynamic_cast<AlsaMicrophoneNode *>(node))
						found.push_back(microphone);
				return found;
			}

			Outcome Show(Agent &agent, const Call &call) const {
				if (!call.args.empty())
					return Result::Error("usage: microphone");
				const auto &world = agent.Head().Controller().World();
				const double now = agent.Head().Platform().Time();
				bool open = false;
				for (const AlsaMicrophoneNode *node : Microphones(agent)) {
					std::string text = node->LocalName() + "  " + node->GetParams().Text("device") + "  ";
					open |= node->IsOpen();
					if (!node->IsOpen())
						text += "not used";
					else if (!node->Problem().empty())
						text += "does not work: " + node->Problem();
					else if (playback_->Playing())
						text += "waits until 'hear' ends";
					else if (const auto level = world.Scalar("audio.level", now)) {
						std::ostringstream loudness;
						loudness.imbue(std::locale::classic());
						loudness << std::fixed << std::setprecision(0) << *level << " dB";
						text += loudness.str() +
						        (world.Bool("audio.speech", now).value_or(false) ? ", someone speaks" : ", no speech");
					} else
						text += "starts";
					call.print(text);
				}
				if (open)
					return Result::Ok();
				if (use_ == "none")
					return Result::Ok("[microphone] in audio.conf turns it off");
				return Result::Error(use_ == "auto" ? "no microphone is connected; 'scan' looks for a new one"
				                                    : "audio.conf names the microphone '" + use_ + "', which is not in the tree");
			}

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

			std::string use_;
			std::shared_ptr<Playback> playback_ = std::make_shared<Playback>();
		};
	} // namespace

	std::unique_ptr<Module> MakeAudioModule() {
		return std::make_unique<AudioModule>();
	}
} // namespace bb
