// Pictures: the cameras, the processors of V_IMG views, see and camera.
#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>

#include "Photo.h"
#include "PipelineCamera.h"
#include "Processors.h"
#include "VirtualCamera.h"
#include "bb/Agent.h"
#include "bb/ConfigFile.h"
#include "bb/Modules.h"
#include "bb/Picture.h"

namespace bb {
	namespace {
		constexpr const char *kAuto = "auto";

		struct CameraConfig {
			std::string main = kAuto; // or a name in the tree
			std::string use = kAuto;  // the real cameras: `auto` for one, `none`, or names
			double seconds = 10, megabytes = 8;
			MotionSettings motion;
			WebcamSettings webcam;
			Streams streams;
			double rate = 5;        // pictures a second of a virtual camera
			double keep_free = 500; // MB on the disk with the photos
		};

		std::string StreamName(const std::string &name) {
			const auto plain = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
			if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0])) ||
			    !std::all_of(name.begin(), name.end(), plain))
				throw std::runtime_error("the name of a stream is made of letters, digits and _, and starts with no digit");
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
						return [&stream = config.streams[StreamName(header.substr(7))]](
						           const std::string &key, const std::string &value) { SetStream(stream, key, value); };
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
			return config;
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
				const auto store =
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
				agent.Commands().Add({"look", "[--on CAMERA]", "shows the newest picture of a camera on BB's display",
				                      [this, &agent](const Call &call) { return Look(agent, call); }, false, true});
				agent.Commands().Add({"look raw", "", "the picture of the last look, for the display",
				                      [this](const Call &call) { return RawLook(call); }, true, false, true});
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

			void Tick(Agent &agent, double) override {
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

			Outcome Look(Agent &agent, const Call &call) {
				std::vector<std::string> args = call.args;
				const auto picture = Newest(agent, args);
				if (!args.empty())
					return Result::Error("usage: look [--on CAMERA]");
				if (picture->data.size() > kMostShown)
					return Result::Error("the picture is too large for the display");
				const std::time_t taken = Taken(agent, *picture);
				std::tm parts{};
				char time[16];
				localtime_r(&taken, &parts);
				std::strftime(time, sizeof time, "%H:%M:%S", &parts);
				looked_ = picture;
				caption_ = picture->camera + "  " + time;
				++agent.State().looks;
				return Result::Ok(picture->camera + Age(agent, *picture));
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
			std::shared_ptr<std::string> main_ = std::make_shared<std::string>();
			std::shared_ptr<Slides> slides_ = std::make_shared<Slides>();
		};
	} // namespace

	std::unique_ptr<Module> MakeCameraModule() {
		return std::make_unique<CameraModule>();
	}
} // namespace bb
