// Pictures: the cameras, the processors of V_IMG views, and the commands about them.
#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>

#include "../agent/llm/Ask.h"
#include "Photo.h"
#include "PipelineCamera.h"
#include "Processors.h"
#include "Tool.h"
#include "VirtualCamera.h"
#include "Watch.h"
#include "bb/Agent.h"
#include "bb/ConfigFile.h"
#include "bb/Devices.h"
#include "bb/Modules.h"
#include "bb/Picture.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		constexpr const char *kAuto = "auto";
		constexpr const char *kInvestigate = "[TOOL] [--on CAMERA] [PHOTO]";

		constexpr double kWarningTime = 30; // s on the display
		constexpr std::size_t kMostWatches = 10;
		constexpr std::size_t kMostSubtitle = 500; // bytes of the text of a tool

		struct CameraConfig {
			std::string main = kAuto; // or a name in the tree
			std::string use = kAuto;  // the real cameras: `auto` for one, `none`, or names
			double seconds = 10, megabytes = 8;
			MotionSettings motion;
			WebcamSettings webcam;
			Streams streams;
			Tools tools;
			WatchList warnings;
			double rate = 5;        // pictures a second of a virtual camera
			double keep_free = 500; // MB on the disk with the photos
		};

		std::string PlainName(const std::string &name) {
			const auto plain = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
			if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0])) ||
			    !std::all_of(name.begin(), name.end(), plain))
				throw std::runtime_error(
				    "the name of a stream, tool or warning is made of letters, digits and _, and starts with no digit");
			return name;
		}

		void SetStream(StreamSettings &stream, const std::string &key, const std::string &value) {
			if (key == "url") {
				const std::size_t host = value.find("://") + 3;
				if ((value.compare(0, 7, "rtsp://") != 0 && value.compare(0, 8, "rtsps://") != 0) || host == value.size())
					throw std::runtime_error("url starts with rtsp:// or rtsps://");
				if (value.substr(host, value.find('/', host) - host).find('@') != std::string::npos)
					throw std::runtime_error("no user or password in a url; use key_file");
				stream.url = value;
			} else if (key == "key_file") {
				stream.key_file = HomePath(value);
				if (stream.key_file.empty() || stream.key_file[0] != '/')
					throw std::runtime_error("key_file starts with / or ~/");
			} else if (key == "width")
				stream.width = ReadNumber(value, 16, 8192);
			else if (key == "rate")
				stream.rate = ReadNumber(value, 0.5, 20);
			else
				throw std::runtime_error("unknown setting '" + key + "'");
		}

		void SetTool(const Agent &agent, ToolSettings &tool, const std::string &key, const std::string &value) {
			if (key == "run") {
				tool.run = SplitWords(value);
				if (tool.run.empty() || tool.run[0].empty())
					throw std::runtime_error("no program given");
				// As for `exec`: a name alone is looked up in $PATH; a path starts at the config folder.
				if (tool.run[0].find('/') != std::string::npos)
					tool.run[0] = agent.Path(HomePath(tool.run[0]));
				if (value.find("{photo}") == std::string::npos)
					throw std::runtime_error("run needs {photo}, where the program finds the photo");
			} else if (key == "timeout")
				tool.timeout = ReadNumber(value, 1, 3600);
			else if (key == "help")
				tool.help = value;
			else
				throw std::runtime_error("unknown setting '" + key + "'");
		}

		void SetWarning(WatchSettings &warning, const std::string &key, const std::string &value) {
			if (key == "condition") {
				ReadCondition(value); // only to check it
				warning.condition = value;
			} else if (key == "text")
				warning.text = value;
			else if (key == "tool")
				warning.tool = value;
			else if (key == "on")
				warning.camera = value;
			else if (key == "every")
				warning.every = ReadNumber(value, 1, 3600);
			else
				throw std::runtime_error("unknown setting '" + key + "'");
		}

		CameraConfig ReadCameraConfig(const Agent &agent) {
			CameraConfig config;
			struct Number {
				const char *section, *name;
				double *value;
				double least, most;
			};
			const std::vector<Number> numbers{
			    {"store", "seconds", &config.seconds, 1, 120},
			    {"store", "megabytes", &config.megabytes, 1, 200},
			    {"motion", "difference", &config.motion.difference, 1, 100},
			    {"motion", "area", &config.motion.area, 0.1, 100},
			    {"motion", "still", &config.motion.still, 0.1, 60},
			    {"virtual", "rate", &config.rate, 0.5, 20},
			    {"webcam", "width", &config.webcam.width, 16, 8192},
			    {"webcam", "height", &config.webcam.height, 16, 8192},
			    {"webcam", "rate", &config.webcam.rate, 0.5, 20},
			    {"photo", "keep_free", &config.keep_free, 0, 1e6},
			};
			for (const std::string file : {"camera.conf", "camera.local.conf"}) {
				if (!std::filesystem::exists(agent.Path(file))) // or a config folder from before there were cameras
					continue;
				ReadConfigFile(agent, file, [&](const std::string &header) -> SetValue {
					if (header.compare(0, 7, "stream ") == 0)
						return [&stream = config.streams[PlainName(header.substr(7))]](
						           const std::string &key, const std::string &value) { SetStream(stream, key, value); };
					if (header.compare(0, 5, "tool ") == 0) { // it replaces the one of the same name in the first file
						ToolSettings &tool = config.tools[PlainName(header.substr(5))] = {};
						return [&](const std::string &key, const std::string &value) { SetTool(agent, tool, key, value); };
					}
					if (header.compare(0, 8, "warning ") == 0) {
						WatchSettings &warning = config.warnings[PlainName(header.substr(8))] = {};
						return [&](const std::string &key, const std::string &value) { SetWarning(warning, key, value); };
					}
					if (header != "camera" && header != "store" && header != "motion" && header != "virtual" &&
					    header != "photo" && header != "webcam")
						throw std::runtime_error("unknown section [" + header + "]");
					return [&, header](const std::string &key, const std::string &value) {
						if (header == "camera" && key == "main") {
							config.main = value;
							return;
						}
						if (header == "camera" && key == "use") {
							config.use = value;
							return;
						}
						for (const Number &number : numbers)
							if (header == number.section && key == number.name) {
								*number.value = ReadNumber(value, number.least, number.most);
								return;
							}
						throw std::runtime_error("unknown setting '" + key + "'");
					};
				});
			}
			for (const auto &[name, stream] : config.streams)
				if (stream.url.empty())
					throw std::runtime_error("camera.conf: [stream " + name + "] has no url");
			for (const auto &[name, tool] : config.tools)
				if (tool.run.empty())
					throw std::runtime_error("camera.conf: [tool " + name + "] has no run setting");
			for (const auto &[name, warning] : config.warnings) {
				if (warning.condition.empty())
					throw std::runtime_error("camera.conf: [warning " + name + "] has no condition");
				if (!warning.tool.empty() && !config.tools.count(warning.tool))
					throw std::runtime_error("camera.conf: [warning " + name + "] names no [tool ...] of camera.conf");
			}
			return config;
		}

		// No more than so many bytes, and no part of a character at the end.
		std::string Shortened(const std::string &text, std::size_t most) {
			if (text.size() <= most)
				return text;
			while (most > 0 && (static_cast<unsigned char>(text[most]) & 0xC0) == 0x80)
				--most;
			return text.substr(0, most) + " ...";
		}

		std::string Decimal(double value, int digits) {
			std::ostringstream text;
			text.imbue(std::locale::classic());
			text << std::fixed << std::setprecision(digits) << value;
			return text.str();
		}

		// Until the pictures have been shown. Prints when something begins to move.
		class SeeJob : public Job {
		  public:
			SeeJob(Agent &agent, std::shared_ptr<Slides> slides, std::string camera, double seconds)
			    : agent_(agent), slides_(std::move(slides)), camera_(std::move(camera)), start_(Now()),
			      deadline_(start_ + seconds + 10), last_motion_(MotionAt()) {}
			~SeeJob() override {
				if (!done_)
					slides_->Stop(camera_);
			}

			std::optional<Result> Poll(const Print &print) override {
				if (const auto motion = MotionAt(); motion && motion != last_motion_) {
					last_motion_ = motion;
					print("motion at " + Decimal(std::max(0.0, *motion - start_), 1) + " s");
				}
				if (slides_->Showing(camera_)) {
					if (Now() <= deadline_)
						return std::nullopt;
					return Result::Error("the virtual camera does not work");
				}
				done_ = true;
				if (const std::string problem = slides_->Problem(camera_); !problem.empty())
					return Result::Error(problem);
				return Result::Ok();
			}

		  private:
			double Now() const { return agent_.Head().Platform().Time(); }
			std::optional<double> MotionAt() const {
				return agent_.Head().Controller().World().Scalar("camera." + camera_ + ".motion_at", Now());
			}

			Agent &agent_;
			std::shared_ptr<Slides> slides_;
			std::string camera_;
			double start_, deadline_;
			std::optional<double> last_motion_;
			bool done_ = false;
		};

		class CameraModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				const CameraConfig config = ReadCameraConfig(agent);
				wanted_ = config.main;
				use_ = config.use;
				rate_ = config.rate;
				keep_free_ = config.keep_free * 1e6;
				const auto store = pictures_ =
				    std::make_shared<PictureStore>(config.seconds, static_cast<std::size_t>(config.megabytes * 1e6));
				HeadNode &head = agent.Head();
				head.Devices().Add(VirtualCameraNode::kType, [this] { return std::make_unique<VirtualCameraNode>(slides_); });
				head.Devices().Add(WebcamNode::kType, [webcam = config.webcam] { return std::make_unique<WebcamNode>(webcam); });
				const auto streams = std::make_shared<const Streams>(config.streams);
				head.Devices().Add(StreamCameraNode::kType, [streams] { return std::make_unique<StreamCameraNode>(streams); });
				for (const auto &entry : *streams)
					head.AddNetworkSensor({entry.first, StreamCameraNode::kType, "RTSP stream"});
				head.AddProcessor([store] { return std::make_unique<PictureProcessor>(store); });
				head.AddProcessor([this, motion = config.motion] { return std::make_unique<SceneProcessor>(motion, main_); });
				agent.Commands().Add({"see", "[--on CAMERA] FILE",
				                      "shows a .jpg file, or those in a folder, to BB's virtual camera",
				                      [this, &agent](const Call &call) { return See(agent, call); }});
				agent.Commands().Add({"camera", "", "lists the cameras and what they see",
				                      [this, &agent](const Call &call) { return Show(agent, call); }, true});
				Command look{"look",
				             "[--on CAMERA] [QUESTION]",
				             "shows the newest picture of a camera on BB's display, or answers QUESTION from what BB sees now",
				             [this, &agent](const Call &call) { return Look(agent, call); },
				             false,
				             true};
				look.free_text = true;
				agent.Commands().Add(look);
				agent.Commands().Add(
				    {"investigate", kInvestigate,
				     "runs a photo, or the newest picture of a camera, through a program; without TOOL, lists them",
				     [this, &agent](const Call &call) { return Investigate(agent, call); }, false, true});
				agent.Commands().Add({"look raw", "", "the picture of the last look, for the display",
				                      [this](const Call &call) { return RawLook(call); }, true, false, true});
				head.AddProcessor([findings = findings_] { return std::make_unique<FindingsProcessor>(findings); });
				agent.Commands().Add(
				    {"warn", "[CONDITION]",
				     "watches what the camera sees and warns each time CONDITION becomes true, until 'warn stop'; "
				     "without CONDITION, lists what is watched",
				     [this, &agent](const Call &call) { return Warn(agent, call); }});
				agent.Commands().Add({"warn stop", "[CONDITION]", "stops watching for CONDITION, or for everything",
				                      [this, &agent](const Call &call) { return StopWarning(agent, call); }});
				for (const char *name : {"photo", "snap"})
					agent.Commands().Add(
					    {name, "[--on CAMERA] [FILE]",
					     std::string("takes a photo: saves the newest picture of a camera") +
					         (name == std::string("snap") ? ", the same as photo" : " in the photos folder"),
					     [this, &agent, name = std::string(name)](const Call &call) { return Photo(agent, call, name); }, false,
					     true});
			}

			void OnHeadRebuilt(Agent &agent) override {
				std::istringstream list(use_);
				std::set<std::string> names;
				for (std::string name; std::getline(list, name, ',');) {
					name.erase(0, name.find_first_not_of(' '));
					names.insert(name.substr(0, name.find_last_not_of(' ') + 1));
				}
				WebcamNode *first = nullptr, *main = nullptr;
				for (MRS::Device::DeviceNode *node : agent.Head().Robot().tree.Nodes())
					if (auto *webcam = dynamic_cast<WebcamNode *>(node); webcam && webcam->Supported()) {
						if (!first)
							first = webcam;
						if (webcam->LocalName() == wanted_)
							main = webcam;
						if (names.count(webcam->LocalName()))
							webcam->Open();
					}
				if (use_ == kAuto && first)
					(main ? main : first)->Open();
				for (MRS::Device::DeviceNode *node : agent.Head().Robot().tree.Nodes())
					if (auto *stream = dynamic_cast<StreamCameraNode *>(node);
					    stream && (use_ == kAuto || names.count(stream->LocalName())))
						stream->Open();
				ChooseMain(agent);
			}

			void Tick(Agent &agent, double t) override {
				CheckWatches(agent, t);
				if (seeing_ && !slides_->Showing(*main_)) {
					seeing_ = false;
					ChooseMain(agent);
				}
			}

		  private:
			// With `auto`, the first real camera in use. Without one it is the virtual camera that it was, or the first.
			void ChooseMain(Agent &agent) {
				if (wanted_ != kAuto) {
					*main_ = wanted_;
					return;
				}
				std::string first;
				bool same = false;
				for (const CameraNode *node : Cameras(agent)) {
					const auto *real = dynamic_cast<const PipelineCameraNode *>(node);
					if (real && real->IsOpen()) {
						*main_ = node->LocalName();
						return;
					}
					if (real)
						continue;
					same |= node->LocalName() == *main_;
					if (first.empty())
						first = node->LocalName();
				}
				if (!same)
					*main_ = first;
			}

			static std::vector<const CameraNode *> Cameras(Agent &agent) {
				std::vector<const CameraNode *> found;
				for (const MRS::Device::DeviceNode *node : agent.Head().Robot().tree.Nodes())
					if (const auto *camera = dynamic_cast<const CameraNode *>(node))
						found.push_back(camera);
				return found;
			}

			Outcome Show(Agent &agent, const Call &call) const {
				if (!call.args.empty())
					return Result::Error("usage: camera");
				const auto &world = agent.Head().Controller().World();
				const double now = agent.Head().Platform().Time();
				bool main = false;
				for (const CameraNode *node : Cameras(agent)) {
					const std::string name = node->LocalName();
					std::string text = name;
					if (name == *main_) {
						text += "  main";
						main = true;
					}
					const auto *real = dynamic_cast<const PipelineCameraNode *>(node);
					const auto *webcam = dynamic_cast<const WebcamNode *>(node);
					if (webcam && !webcam->Supported())
						text += "  BB can use only cameras on USB yet";
					else if (real && !real->IsOpen())
						text += "  not used";
					else if (real && !real->Problem().empty())
						text += "  does not work: " + real->Problem();
					else if (const auto picture = RecentPictures(agent.Head()).Newest(name)) {
						text += "  " + std::to_string(picture->width) + "x" + std::to_string(picture->height);
						if (const auto light = world.Scalar("camera." + name + ".light", now))
							text += ", light " + Decimal(*light, 0) + " %, " +
							        (world.Bool("camera." + name + ".motion", now).value_or(false) ? "motion" : "no motion");
						else
							text += ", last picture " + Decimal(now - picture->time, 0) + " s ago";
					} else
						text += real ? "  starts" : "  no picture yet";
					call.print(text);
				}
				if (!main && wanted_ != kAuto)
					return Result::Error("camera.conf names the camera '" + wanted_ + "', which BB cannot use");
				return Result::Ok();
			}

			Outcome See(Agent &agent, const Call &call) {
				const bool named = call.args.size() == 3 && call.args[0] == "--on";
				if (call.args.size() != 1 && !named)
					return Result::Error("usage: see [--on CAMERA] FILE");
				std::string camera = named ? call.args[1] : "";
				bool found = false;
				for (const CameraNode *node : Cameras(agent))
					if (node->TypeKey() == VirtualCameraNode::kType && (camera.empty() || node->LocalName() == camera)) {
						camera = node->LocalName();
						found = true;
						break;
					}
				if (!found)
					return Result::Error(camera.empty()
					                         ? std::string("bb.mrsd has no camera of the type ") + VirtualCameraNode::kType
					                         : "no virtual camera '" + camera + "'");
				if (slides_->Showing(camera))
					return Result::Error("the virtual camera still sees other pictures");
				std::vector<std::string> files = FindPictures(agent.Path(call.args.back(), call.network));
				ReadPicture(files[0]); // so that a wrong file is an error at once
				const double seconds = static_cast<double>(files.size()) / rate_;
				if (wanted_ == kAuto) { // until the show ends, when there is a real one
					*main_ = camera;
					seeing_ = true;
				}
				auto job = std::make_unique<SeeJob>(agent, slides_, camera, seconds);
				slides_->Start(camera, std::move(files), rate_);
				return job;
			}

			// The newest picture, of the camera after "--on" or else the main one. Takes these words from `args`.
			PictureStore::Pointer Newest(Agent &agent, std::vector<std::string> &args) const {
				std::string name = *main_;
				if (args.size() > 1 && args[0] == "--on") {
					name = args[1];
					args.erase(args.begin(), args.begin() + 2);
				}
				bool found = false;
				for (const CameraNode *node : Cameras(agent))
					found = found || node->LocalName() == name;
				if (!found)
					throw std::runtime_error(name.empty() ? std::string("BB has no camera that it can use")
					                                      : "no camera '" + name + "' that BB can use; 'camera' lists them");
				PictureStore::Pointer picture = RecentPictures(agent.Head()).Newest(name);
				if (!picture)
					throw std::runtime_error("no picture from " + name + " yet");
				return picture;
			}

			static std::time_t Taken(Agent &agent, const Picture &picture) {
				return std::time(nullptr) - static_cast<std::time_t>(agent.Head().Platform().Time() - picture.time);
			}

			// What to add to a result, so that nobody takes an old picture for a new one.
			static std::string Age(Agent &agent, const Picture &picture) {
				const double age = agent.Head().Platform().Time() - picture.time;
				return age < 3 ? "" : ", taken " + Decimal(age, 0) + " s ago";
			}

			// The name of its camera, and when it was taken.
			static std::string Caption(Agent &agent, const Picture &picture) {
				const std::time_t taken = Taken(agent, picture);
				std::tm parts{};
				char time[16];
				localtime_r(&taken, &parts);
				std::strftime(time, sizeof time, "%H:%M:%S", &parts);
				return picture.camera + "  " + time;
			}

			// Shows a picture on the display. False when it is too large for that.
			bool ShowPicture(Agent &agent, PictureStore::Pointer picture, std::string caption) {
				if (picture->data.size() > kMostShown)
					return false;
				looked_ = std::move(picture);
				caption_ = std::move(caption);
				++agent.State().looks;
				return true;
			}

			Outcome Look(Agent &agent, const Call &call) {
				// As free text, all of it can be one word.
				std::string text;
				for (const std::string &word : call.args)
					text += (text.empty() ? "" : " ") + word;
				std::vector<std::string> args;
				if (std::istringstream words(text); text.compare(0, 5, "--on ") == 0) {
					args.resize(2);
					words >> args[0] >> args[1];
					if (!std::getline(words >> std::ws, text))
						text.clear();
				}
				const auto picture = Newest(agent, args);
				if (!args.empty() || text == "--on")
					return Result::Error("usage: look [--on CAMERA] [QUESTION]");
				const bool shown = ShowPicture(agent, picture, Caption(agent, *picture));
				if (!text.empty())
					return AskAboutPicture(agent, "", {text, picture->data, picture->width, picture->height});
				if (!shown)
					return Result::Error("the picture is too large for the display");
				return Result::Ok(picture->camera + Age(agent, *picture));
			}

			// A photo by its name in the photos folder, or by a path as in other commands.
			static PictureStore::Pointer ReadPhoto(Agent &agent, const std::string &wanted, bool network) {
				const std::string path = wanted.find('/') == std::string::npos ? PhotoPath(agent.PhotosFolder(), wanted, 0, true)
				                                                               : agent.Path(wanted, network);
				Picture photo = ReadPicture(path);
				photo.camera = path.substr(path.rfind('/') + 1);
				return std::make_shared<const Picture>(std::move(photo));
			}

			// Whether a word is a photo, where it could also be the first one of a question.
			static bool IsPhoto(Agent &agent, const std::string &word) {
				std::error_code error;
				return IsJpegName(word) || word.compare(0, 7, "photos/") == 0 ||
				       (word.find_first_of("/ ?") == std::string::npos &&
				        std::filesystem::exists(agent.PhotosFolder() + "/" + word + ".jpg", error));
			}

			Outcome Investigate(Agent &agent, const Call &call) {
				const Tools tools = ReadCameraConfig(agent).tools;
				std::vector<std::string> args = call.args;
				if (args.empty()) {
					if (tools.empty())
						return Result::Ok("no tools in camera.conf");
					std::size_t width = 0;
					for (const auto &entry : tools)
						width = std::max(width, entry.first.size());
					for (const auto &[name, tool] : tools)
						call.print(tool.help.empty() ? name : name + std::string(width + 2 - name.size(), ' ') + tool.help);
					return Result::Ok(
					    "--model NAME in place of TOOL asks a language model from llm.conf, which gets the picture");
				}
				std::string model;
				if (args[0] == "--model") {
					if (call.source == Source::LLM) // the one way for a picture to leave your network
						return Result::Error("a language model may not choose who gets a picture; type the command yourself");
					if (args.size() < 2)
						return Result::Error("--model needs the name of a language model; 'llm use' lists them");
					model = args[1];
					args.erase(args.begin());
				}
				const std::string name = args[0];
				args.erase(args.begin());
				const auto tool = tools.find(name);
				if (model.empty() && tool == tools.end())
					return Result::Error("no tool '" + name + "' in camera.conf; 'investigate' lists them");

				PictureStore::Pointer photo;
				std::string caption;
				if (!args.empty() && args[0] != "--on" && (model.empty() || IsPhoto(agent, args[0]))) {
					photo = ReadPhoto(agent, args[0], call.network);
					caption = photo->camera;
					args.erase(args.begin());
				} else {
					photo = Newest(agent, args);
					caption = Caption(agent, *photo);
				}

				if (!model.empty()) {
					std::string text;
					for (const std::string &word : args)
						text += (text.empty() ? "" : " ") + word;
					auto job = AskAboutPicture(
					    agent, model,
					    {text.empty() ? "What is in this picture?" : text, photo->data, photo->width, photo->height});
					ShowPicture(agent, photo, caption);
					return job;
				}
				if (!args.empty())
					return Result::Error(std::string("usage: investigate ") + kInvestigate);
				return RunTool(name, tool->second, agent.Path("."), photo->data,
				               [this, &agent, caption = name + "  " + caption](const std::string &text,
				                                                               const PictureStore::Pointer &changed) {
					               const bool shown = !changed || ShowPicture(agent, changed, caption);
					               try {
						               if (!text.empty())
							               FindDevice<DisplayNode>(agent.Head()).ShowText(Shortened(text, kMostSubtitle));
					               } catch (const std::exception &) {
						               // Without a display, the printed text is all there is.
					               }
					               return Result::Ok(shown ? "" : "the changed photo is too large for the display");
				               });
			}

			Outcome RawLook(const Call &call) const {
				if (call.network) // pictures leave BB only when the owner has a command for that
					return Result::Error("not for commands from the network");
				if (!looked_)
					return Result::Error("nothing was looked at yet");
				for (const std::string &line : WriteShown({caption_, looked_->data}))
					call.print(line);
				return Result::Ok();
			}

			void CheckWatches(Agent &agent, double t) {
				if (!warning_.empty() && t >= warning_ends_) { // unless something else is shown by now
					if (agent.State().message == warning_)
						agent.State().message.clear();
					warning_.clear();
				}
				for (Watch &watch : watches_) {
					watch.RunTool(t, agent.Path("."), *main_, *pictures_, *findings_);
					if (!watch.Check(agent.Head().Controller().World(), t))
						continue;
					++agent.State().warnings;
					const std::time_t now = std::time(nullptr);
					std::tm parts{};
					char time[16];
					localtime_r(&now, &parts);
					std::strftime(time, sizeof time, "%H:%M:%S", &parts);
					try {
						FindDevice<DisplayNode>(agent.Head()).ShowText(std::string(time) + "  " + watch.Text());
						warning_ = agent.State().message;
						warning_ends_ = t + kWarningTime;
					} catch (const std::exception &) {
						// Without a display, `warn` still tells about it.
					}
				}
			}

			static std::string Joined(const std::vector<std::string> &words) {
				std::string text;
				for (const std::string &word : words)
					text += (text.empty() ? "" : " ") + word;
				return text;
			}

			Outcome Warn(Agent &agent, const Call &call) {
				const CameraConfig config = ReadCameraConfig(agent);
				if (call.args.empty()) {
					for (const Watch &watch : watches_)
						call.print(watch.Describe(agent.Head().Controller().World(), agent.Head().Platform().Time()));
					std::string names;
					for (const auto &entry : config.warnings)
						names += (names.empty() ? "" : ", ") + entry.first;
					return Result::Ok(std::string(watches_.empty() ? "nothing is watched; " : "") + "camera.conf has " +
					                  (names.empty() ? "no warnings" : names));
				}
				const std::string name = Joined(call.args);
				for (const Watch &watch : watches_)
					if (watch.Name() == name)
						return Result::Error("that is watched already");
				if (watches_.size() == kMostWatches)
					return Result::Error("no more than " + std::to_string(kMostWatches) + " at a time; 'warn stop' ends them");
				WatchSettings settings;
				std::optional<ToolSettings> tool;
				if (const auto known = config.warnings.find(name); known != config.warnings.end()) {
					settings = known->second;
					if (!settings.tool.empty())
						tool = config.tools.at(settings.tool);
				} else if (name.find_first_of(". ") == std::string::npos)
					return Result::Error("no warning '" + name + "' in camera.conf; 'warn' lists them");
				else
					settings.condition = name;
				watches_.emplace_back(name, std::move(settings), std::move(tool));
				TellWatched(agent);
				return Result::Ok("'warn stop' ends it");
			}

			// Which fields are watched, for the pages about them.
			void TellWatched(Agent &agent) const {
				agent.Watched().clear();
				for (const Watch &watch : watches_)
					for (FieldWatch &field : FieldsIn(watch.Condition(), watch.Name()))
						agent.Watched().push_back(std::move(field));
			}

			Outcome StopWarning(Agent &agent, const Call &call) {
				const std::string name = Joined(call.args);
				const std::size_t before = watches_.size();
				if (name.empty())
					watches_.clear();
				else
					watches_.erase(std::remove_if(watches_.begin(), watches_.end(),
					                              [&](const Watch &watch) { return watch.Name() == name; }),
					               watches_.end());
				if (watches_.size() == before)
					return Result::Error(name.empty() ? "nothing is watched"
					                                  : "'" + name + "' is not watched; 'warn' lists what is");
				TellWatched(agent);
				return Result::Ok();
			}

			Outcome Photo(Agent &agent, const Call &call, const std::string &name) const {
				std::vector<std::string> args = call.args;
				const auto picture = Newest(agent, args);
				if (args.size() > 1)
					return Result::Error("usage: " + name + " [--on CAMERA] [FILE]");
				const std::string &folder = agent.PhotosFolder();
				const std::string path = PhotoPath(folder, args.empty() ? "" : args[0], Taken(agent, *picture), call.network);
				if (std::error_code error;
				    !std::filesystem::exists(folder, error) && path.compare(0, folder.size(), folder) == 0) {
					std::filesystem::create_directory(folder, error);
					std::filesystem::permissions(folder, std::filesystem::perms::owner_all, error);
				}
				SavePhoto(path, picture->data, keep_free_);
				const bool inside = path.compare(0, folder.size() + 1, folder + "/") == 0;
				return Result::Ok("saved " + (inside ? "photos" + path.substr(folder.size()) : path) + Age(agent, *picture));
			}

			std::string wanted_, use_;
			bool seeing_ = false; // the main camera is the virtual one that `see` uses
			double rate_ = 5, keep_free_ = 0;
			PictureStore::Pointer looked_; // by the last `look`
			std::string caption_;
			std::shared_ptr<PictureStore> pictures_;
			std::shared_ptr<Findings> findings_ = std::make_shared<Findings>();
			std::vector<Watch> watches_;
			std::string warning_; // as shown on the display
			double warning_ends_ = 0;
			std::shared_ptr<std::string> main_ = std::make_shared<std::string>();
			std::shared_ptr<Slides> slides_ = std::make_shared<Slides>();
		};
	} // namespace

	std::vector<std::string> ToolNames(const Agent &agent) {
		std::vector<std::string> names;
		for (const auto &[name, tool] : ReadCameraConfig(agent).tools)
			names.push_back(tool.help.empty() ? name : name + " (" + tool.help + ")");
		return names;
	}

	std::vector<std::string> WarningNames(const Agent &agent) {
		std::vector<std::string> names;
		for (const auto &[name, warning] : ReadCameraConfig(agent).warnings)
			names.push_back(name + (warning.text.empty() ? "" : " (" + warning.text + ")"));
		return names;
	}

	std::unique_ptr<Module> MakeCameraModule() {
		return std::make_unique<CameraModule>();
	}
} // namespace bb
