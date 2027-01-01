// What BB is aware of: its sensors, the view processors, and the fields of its world. Only reads.
#include <algorithm>
#include <cmath>
#include <ctime>
#include <functional>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>

#include "Records.h"
#include "Visualizers.h"
#include "bb/Agent.h"
#include "bb/Audio.h"
#include "bb/Awareness.h"
#include "bb/Camera.h"
#include "bb/Modules.h"
#include "bb/Picture.h"
#include "bb/Text.h"
#include "bb/WavFile.h"

namespace bb {
	namespace {
		using MRS::Device::CapabilityKind;
		using MRS::Device::DeviceNode;
		using MRS::Environment::FieldValue;
		using MRS::Environment::View;
		using MRS::Environment::Worldview;

		constexpr double kStart = 10;   // s that a sensor may take until its first view
		constexpr double kMinute = 60;  // s of the past that are shown
		constexpr int kParts = 120;     // of that minute, for a small graph
		constexpr int kFineParts = 600; // and for a large one
		constexpr int kMostBefore = 20; // words that a field was before

		std::string Decimal(double value, int digits) {
			std::ostringstream text;
			text.imbue(std::locale::classic());
			text << std::fixed << std::setprecision(digits) << value;
			return text.str();
		}

		bool EndsWith(const std::string &text, const std::string &end) {
			return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
		}

		bool IsUnder(const std::string &path, const std::string &group) {
			return path == group || path.compare(0, group.size() + 1, group + ".") == 0;
		}

		// Of the fields that BB itself writes. MRS has no units in its fields.
		std::string Unit(const std::string &path) {
			if (path == "audio.level")
				return " dB";
			if (IsUnder(path, "camera") && EndsWith(path, ".light"))
				return " %";
			if (path == "time" || path == "audio.speech_start" || path == "audio.speech_end" ||
			    (IsUnder(path, "camera") && EndsWith(path, ".motion_at")))
				return " s";
			return "";
		}

		std::string Number(const std::string &path, double value) {
			const double size = std::abs(value);
			return Decimal(value, IsUnder(path, "geo") ? 6 : size == std::floor(size) && size < 1e15 ? 0 : size < 10 ? 2 : 1);
		}

		std::string Text(const std::string &path, const FieldValue &value) {
			if (const double *number = std::get_if<double>(&value))
				return Number(path, *number) + Unit(path);
			if (const bool *flag = std::get_if<bool>(&value))
				return *flag ? "yes" : "no";
			return CleanLine(std::get<std::string>(value));
		}

		std::string Join(const std::vector<std::string> &words, const std::string &between = ", ") {
			std::string text;
			for (const std::string &word : words)
				text += (text.empty() ? "" : between) + word;
			return text;
		}

		std::string Ago(double seconds) {
			return Decimal(std::max(0.0, seconds), seconds < 10 ? 1 : 0) + " s ago";
		}

		// Columns that are as wide as they have to be. The last one of a row may be longer.
		void PrintTable(const std::vector<std::vector<std::string>> &rows, const Print &print) {
			std::vector<std::size_t> widths;
			for (const auto &row : rows)
				for (std::size_t i = 0; i + 1 < row.size(); ++i) {
					widths.resize(std::max(widths.size(), i + 1));
					widths[i] = std::max(widths[i], row[i].size());
				}
			for (const auto &row : rows) {
				std::string line;
				for (std::size_t i = 0; i < row.size(); ++i)
					line += row[i] + (i + 1 < row.size() ? std::string(widths[i] + 2 - row[i].size(), ' ') : "");
				print(line.substr(0, line.find_last_not_of(' ') + 1));
			}
		}

		// The same for views with the same content. Real sound and real pictures are never twice the same.
		std::optional<std::size_t> PrintOf(const View &view) {
			if (view.code == kImageView)
				return std::hash<std::string>()(view.text);
			// The portions differ in length, so only sound that stands still can be told.
			if (view.code == kAudioView && view.values.size() > 1 &&
			    std::all_of(view.values.begin() + 2, view.values.end(), [&](double v) { return v == view.values[1]; }))
				return std::hash<double>()(view.values[1]);
			return std::nullopt;
		}

		// How loud a microphone was in each part of the last seconds.
		class WaveRecord {
		  public:
			static constexpr double kSeconds = 10;
			static constexpr int kParts = 400;

			void Add(const View &view) {
				if (view.values.size() < 2 || view.values[0] < 1)
					return;
				rate_ = view.values[0];
				const std::size_t count = view.values.size() - 1;
				for (std::size_t i = 0; i < count;) {
					const long part = PartOf(view.stamp + static_cast<double>(i) / rate_);
					double &peak = peaks_.emplace(part, 0).first->second;
					// The samples that are in the same part.
					const double end = (static_cast<double>(part + 1) * kSeconds / kParts - view.stamp) * rate_;
					const auto next = std::clamp(static_cast<std::size_t>(std::ceil(std::max(0.0, end))), i + 1, count);
					for (; i < next; ++i)
						peak = std::max(peak, std::abs(view.values[i + 1]));
				}
				peaks_.erase(peaks_.begin(), peaks_.lower_bound(PartOf(view.stamp) - kParts - 1));
			}

			double Rate() const { return rate_; }

			// When the last sound without a gap began and ended, at most kSeconds long.
			std::pair<double, double> Stretch() const {
				auto first = peaks_.rbegin();
				for (auto next = first; next != peaks_.rend() && first->first - next->first <= kParts / kSeconds; ++next)
					first = next;
				const double end = static_cast<double>(peaks_.rbegin()->first + 1) * kSeconds / kParts;
				return {std::max(end - kSeconds, static_cast<double>(first->first) * kSeconds / kParts), end};
			}

			std::vector<std::optional<double>> Levels(double now) const {
				std::vector<std::optional<double>> levels(kParts);
				const long first = PartOf(now) - kParts + 1;
				for (auto peak = peaks_.lower_bound(first); peak != peaks_.end() && peak->first < first + kParts; ++peak)
					levels[static_cast<std::size_t>(peak->first - first)] =
					    std::round(200 * std::log10(std::max(peak->second, 1.0) / 32768)) / 10;
				return levels;
			}

		  private:
			static long PartOf(double t) { return static_cast<long>(std::floor(t * kParts / kSeconds)); }

			double rate_ = 0;
			std::map<long, double> peaks_; // the loudest sample of each part, by its number since time 0
		};

		struct SensorInfo {
			SensorLine line;
			std::vector<std::string> codes;
			std::vector<const ViewRecord *> records; // of these codes; null where no view came yet
		};

		// Numbers over time for other programs. The times are in seconds, and 0 is now.
		class CsvFile {
		  public:
			CsvFile(double now, const std::vector<std::string> &names) : now_(now) {
				text_.imbue(std::locale::classic());
				text_ << "time";
				for (const std::string &name : names)
					text_ << ',' << name;
				text_ << '\n';
			}
			CsvFile &Time(double t) {
				text_ << std::fixed << std::setprecision(3) << t - now_;
				return *this;
			}
			CsvFile &Value(const FieldValue &value) {
				text_ << ',' << std::defaultfloat << std::setprecision(10);
				if (const auto *word = std::get_if<std::string>(&value)) {
					text_ << '"';
					for (const char c : *word)
						text_ << (c == '"' ? "\"\"" : std::string(1, c));
					text_ << '"';
				} else if (const bool *flag = std::get_if<bool>(&value))
					text_ << (*flag ? 1 : 0);
				else
					text_ << std::get<double>(value);
				return *this;
			}
			void End() { text_ << '\n'; }
			std::string Text() const { return text_.str(); }

		  private:
			const double now_;
			std::ostringstream text_;
		};

		DataKind KindOf(const std::string &code) {
			return code == kImageView ? DataKind::PICTURE : code == kAudioView ? DataKind::SOUND : DataKind::VALUES;
		}

		// The answer to a command: for people, or for programs when `raw`.
		Result Answer(const Call &call, bool raw, const Awareness &awareness, const std::vector<std::vector<std::string>> &rows,
		              const std::string &message = {}) {
			if (!raw)
				PrintTable(rows, call.print);
			else
				for (const std::string &line : WriteAwareness(awareness))
					call.print(line);
			return Result::Ok(message);
		}

		Result Answer(const Call &call, bool raw, const std::vector<Detail> &details) {
			std::vector<std::vector<std::string>> rows;
			for (const Detail &detail : details)
				rows.push_back({detail.name, detail.value});
			Awareness awareness;
			awareness.details = details;
			return Answer(call, raw, awareness, rows);
		}

		class WorldModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				agent.Head().SetViewListener([this](const View &view, double t) {
					views_[{view.source, view.code}].Add(view, t, PrintOf(view));
					if (view.code == kAudioView)
						waves_[view.source].Add(view);
				});
				// With `with`, the command can also give what it finds to a program.
				const auto add = [&agent](const std::string &name, const std::string &what, bool with, const std::string &help,
				                          auto run) {
					agent.Commands().Add({name, "[" + what + (with ? " [--with PROGRAM]]" : "]"), help,
					                      [run](const Call &call) { return run(call, false); }, true});
					Command raw{name + " raw", "[" + what + "]", "the same for programs, such as the display",
					            [run](const Call &call) { return run(call, true); }, true};
					raw.quiet = true;
					agent.Commands().Add(std::move(raw));
				};
				add("sensors", "NAME", true, "lists the sensors and whether they work, or tells more about one",
				    [this, &agent](const Call &call, bool raw) {
					    return !raw && HasWith(call) ? DrawSensor(agent, call) : Sensors(agent, call, raw);
				    });
				add("processors", "NAME", false,
				    "lists what turns the views of the sensors into world fields, or tells more about one",
				    [&agent](const Call &call, bool raw) { return Processors(agent, call, raw); });
				add("world", "FIELD", true, "lists the world fields, which tasks and 'warn' can use, or tells more about one",
				    [this, &agent](const Call &call, bool raw) {
					    return !raw && HasWith(call) ? DrawField(agent, call) : World(agent, call, raw);
				    });
			}

			void OnHeadRebuilt(Agent &agent) override {
				views_.clear();
				waves_.clear();
				fields_.Clear();
				built_ = agent.Head().Platform().Time();
			}

			void Tick(Agent &agent, double t) override { fields_.Update(agent.Head().Controller().World(), t); }

		  private:
			static bool HasWith(const Call &call) {
				return std::find(call.args.begin(), call.args.end(), "--with") != call.args.end();
			}

			// The program after `NAME --with`. Throws std::runtime_error when the command may not have one.
			static Visualizers::value_type Wanted(const Agent &agent, const Call &call, const std::string &command) {
				if (call.read_only)
					throw std::runtime_error(std::string(kReadOnly) + ", and --with starts a program");
				if (call.args.size() != 3 || call.args[1] != "--with")
					throw std::runtime_error("usage: " + command + " --with PROGRAM");
				const Visualizers all = ReadVisualizers(agent);
				const auto found = all.find(call.args[2]);
				if (found == all.end())
					throw std::runtime_error("no program '" + call.args[2] + "' in world.conf or camera.conf");
				return *found;
			}

			static std::string WrongKind(const Agent &agent, const Visualizers::value_type &program, DataKind has) {
				std::vector<std::string> kinds;
				for (const DataKind kind : program.second.draws)
					kinds.emplace_back(Name(kind));
				const std::vector<std::string> others = NamesFor(ReadVisualizers(agent), has);
				return program.first + " draws " + Join(kinds, " or ") + ", not " + Name(has) +
				       (others.empty() ? "; no program in world.conf does" : "; for that: " + Join(others));
			}

			// Gives data from time t to a program, and shows what that makes of it.
			static Outcome Draw(Agent &agent, const Visualizers::value_type &program, const std::string &of, double t,
			                    const ToolInput &input) {
				const std::time_t clock =
				    std::time(nullptr) - static_cast<std::time_t>(std::max(0.0, agent.Head().Platform().Time() - t));
				std::tm parts{};
				char time[16];
				localtime_r(&clock, &parts);
				std::strftime(time, sizeof time, "%H:%M:%S", &parts);
				return RunTool(
				    program.first, program.second.tool, agent.Path("."), input,
				    [&agent, caption = program.first + "  " + of + "  " + time](const std::string &text, const auto &made) {
					    return ShowFindings(agent, caption, text, made);
				    });
			}

			Outcome DrawSensor(Agent &agent, const Call &call) const {
				const auto program = Wanted(agent, call, "sensors NAME");
				const std::string &name = call.args[0];
				const std::vector<SensorInfo> sensors = FindSensors(agent);
				const auto sensor =
				    std::find_if(sensors.begin(), sensors.end(), [&name](const SensorInfo &s) { return s.line.name == name; });
				if (sensor == sensors.end())
					return Result::Error("no sensor '" + name + "'; 'sensors' lists them");
				if (sensor->codes.empty())
					return Result::Error("BB reads nothing from " + name + " yet");
				const double now = agent.Head().Platform().Time();
				bool fits = false;
				for (std::size_t i = 0; i < sensor->codes.size(); ++i) {
					const DataKind kind = KindOf(sensor->codes[i]);
					if (!program.second.draws.count(kind))
						continue;
					fits = true;
					const ViewRecord *record = sensor->records[i];
					if (!record)
						continue;
					if (kind == DataKind::PICTURE) {
						if (const auto picture = NewestPicture(agent, name))
							return Draw(agent, program, name, picture->time, {"jpg", picture->data});
					} else if (kind == DataKind::SOUND) {
						if (const auto wave = waves_.find(name); wave != waves_.end()) {
							const auto [from, to] = wave->second.Stretch();
							const Sound sound = RecentAudio(agent.Head()).Between(from, to);
							if (!sound.samples.empty())
								return Draw(agent, program, name, sound.End(), {"wav", WavFile(sound.rate, sound.samples)});
						}
					} else if (!record->Past().empty()) {
						std::vector<std::string> names;
						for (std::size_t k = 0; k < record->Values().size(); ++k)
							names.push_back(ValueName(sensor->codes[i], k));
						CsvFile file(now, names);
						for (const auto &sample : record->Past()) {
							file.Time(sample.t);
							for (const double value : sample.values)
								file.Value(value);
							file.End();
						}
						return Draw(agent, program, name, now, {"csv", file.Text()});
					}
				}
				return Result::Error(fits ? name + " has given nothing to draw yet"
				                          : WrongKind(agent, program, KindOf(sensor->codes[0])));
			}

			Outcome DrawField(Agent &agent, const Call &call) const {
				const auto program = Wanted(agent, call, "world FIELD");
				const std::string &path = call.args[0];
				const Worldview &world = agent.Head().Controller().World();
				const double now = agent.Head().Platform().Time();
				if (!world.Raw(path))
					return Result::Error("no value of a field '" + path + "'; 'world' lists them");
				if (!program.second.draws.count(DataKind::VALUES))
					return Result::Error(WrongKind(agent, program, DataKind::VALUES));
				CsvFile file(now, {path});
				if (const auto *history = world.History(path))
					for (const auto &sample : history->Window(now - kMinute, now))
						file.Time(sample.stamp).Value(sample.value).End();
				else if (const auto *changes = fields_.Changes(path))
					for (std::size_t i = 0; i < changes->size(); ++i) {
						const auto &change = (*changes)[i];
						if (change.value && (i + 1 == changes->size() || (*changes)[i + 1].t > now - kMinute))
							file.Time(std::max(change.t, now - kMinute)).Value(*change.value).End();
					}
				return Draw(agent, program, path, now, {"csv", file.Text()});
			}

			// For the details of a sensor or a field: which programs can draw it.
			static void AddPrograms(const Agent &agent, const std::set<DataKind> &kinds, std::vector<Detail> &rows) {
				try {
					const Visualizers all = ReadVisualizers(agent);
					std::set<std::string> names;
					for (const DataKind kind : kinds)
						for (const std::string &name : NamesFor(all, kind))
							names.insert(name);
					if (!names.empty())
						rows.push_back({"draw", "--with " + Join({names.begin(), names.end()})});
				} catch (const std::runtime_error &e) { // a mistake in a file is no reason to show nothing
					rows.push_back({"draw", e.what(), true});
				}
			}

			std::vector<SensorInfo> FindSensors(Agent &agent) const {
				const double now = agent.Head().Platform().Time();
				std::vector<SensorInfo> sensors;
				std::map<std::string, int> givers; // of each code
				for (const DeviceNode *node : agent.Head().Robot().tree.Nodes()) {
					SensorInfo info;
					for (const auto &capability : node->Capabilities())
						if (capability.kind == CapabilityKind::View)
							info.codes.push_back(capability.code), ++givers[capability.code];
					if (info.codes.empty() && node->Kind() != MRS::Device::NodeKind::Sensor)
						continue;
					info.line.name = node->LocalName();
					info.line.port = Port(agent, info.line.name);
					info.line.views = Join(info.codes, " ");
					sensors.push_back(std::move(info));
				}
				auto sensor = sensors.begin();
				for (const DeviceNode *node : agent.Head().Robot().tree.Nodes())
					if (sensor != sensors.end() && node->LocalName() == sensor->line.name)
						Judge(*node, givers, now, *sensor++);
				return sensors;
			}

			void Judge(const DeviceNode &node, const std::map<std::string, int> &givers, double now, SensorInfo &info) const {
				using State = SensorLine::State;
				const ViewRecord *newest = nullptr;
				for (const std::string &code : info.codes) {
					auto found = views_.find({info.line.name, code});
					// Most sensors of MRS do not put their name on a view. That does not matter when no other gives such views.
					if (found == views_.end() && givers.at(code) == 1)
						found = views_.find({"", code});
					info.records.push_back(found == views_.end() ? nullptr : &found->second);
					if (found != views_.end() && (!newest || found->second.Last() > newest->Last()))
						newest = &found->second;
				}
				if (newest)
					info.line.age = now - newest->Last();
				const auto *own = dynamic_cast<const SensorState *>(&node);
				const auto fail = [&info](const std::string &why) {
					info.line.state = State::FAILS;
					info.line.note = why;
				};
				if (!node.Available())
					return fail(node.GetParams().Has("address") ? "nothing connected" : node.FaultReason());
				if (own && !own->Unused().empty()) {
					info.line.note = own->Unused();
					return;
				}
				if (own && !own->Problem().empty())
					return fail(own->Problem());
				if (info.codes.empty()) {
					info.line.note = "BB reads nothing from it yet";
					return;
				}
				for (const ViewRecord *record : info.records) {
					if (!record)
						continue;
					if (record->Late(now))
						return fail("late: it gave views regularly, and has stopped");
					if (const auto since = record->StuckSince(now))
						return fail("stuck: nothing in its views has changed for " + Decimal(now - *since, 0) + " s");
				}
				if (!newest && now - built_ > kStart)
					return fail("it has given no view yet");
				if (newest) {
					info.line.state = State::WORKS;
					info.line.rate = newest->Rate();
				} else
					info.line.note = "starts";
			}

			static std::string Port(Agent &agent, const std::string &name) {
				for (const DeviceStatus &device : agent.State().devices)
					if (device.name == name)
						return device.detail;
				return "";
			}

			static std::string Rate(const std::optional<double> &rate) {
				return rate ? Decimal(*rate, *rate < 10 ? 1 : 0) + "/s" : "-";
			}

			static std::string Last(const std::optional<double> &age) { return age ? Ago(*age) : "never"; }

			Outcome Sensors(Agent &agent, const Call &call, bool raw) const {
				if (call.args.size() > 1)
					return Result::Error("usage: sensors [NAME]");
				const std::vector<SensorInfo> sensors = FindSensors(agent);
				if (!call.args.empty()) {
					for (const SensorInfo &sensor : sensors)
						if (sensor.line.name == call.args[0]) {
							Awareness awareness;
							if (raw)
								AddNewest(agent, sensor, !call.network, awareness);
							awareness.details = Sensor(agent, sensor, sensors, raw);
							std::vector<std::vector<std::string>> rows;
							for (const Detail &detail : awareness.details)
								rows.push_back({detail.name, detail.value});
							return Answer(call, raw, awareness, rows, raw ? Last(sensor.line.age) : "");
						}
					return Result::Error("no sensor '" + call.args[0] + "'; 'sensors' lists them");
				}
				Awareness awareness;
				std::vector<std::vector<std::string>> rows;
				std::map<SensorLine::State, int> count;
				for (const SensorInfo &sensor : sensors) {
					const SensorLine &s = sensor.line;
					++count[s.state];
					rows.push_back({s.name, Name(s.state), s.views.empty() ? "-" : s.views, Rate(s.rate), Last(s.age), s.note});
					awareness.sensors.push_back(s);
				}
				return Answer(call, raw, awareness, rows,
				              std::to_string(sensors.size()) + (sensors.size() == 1 ? " sensor, " : " sensors, ") +
				                  std::to_string(count[SensorLine::State::WORKS]) + " work, " +
				                  std::to_string(count[SensorLine::State::FAILS]) + " fail");
			}

			// The newest view of a sensor, for a display. Pictures and sound leave BB only when the owner has a command for that.
			void AddNewest(Agent &agent, const SensorInfo &sensor, bool media, Awareness &awareness) const {
				const double now = agent.Head().Platform().Time();
				for (std::size_t i = 0; i < sensor.codes.size(); ++i) {
					const std::string &code = sensor.codes[i];
					const ViewRecord *record = sensor.records[i];
					if (code == kImageView) {
						const auto picture = media ? NewestPicture(agent, sensor.line.name) : nullptr;
						if (picture && picture->data.size() <= kMostShown)
							awareness.picture = picture->data;
					} else if (code == kAudioView) {
						const auto wave = waves_.find(sensor.line.name);
						if (!media || wave == waves_.end())
							continue;
						awareness.wave = {WaveRecord::kSeconds, wave->second.Levels(now),
						                  FlagPast("audio.speech", now, WaveRecord::kSeconds, WaveRecord::kParts)};
					} else if (record)
						for (std::size_t k = 0; k < record->Values().size(); ++k) {
							FieldLine number;
							number.kind = FieldLine::Kind::NUMBER;
							number.path = ValueName(code, k);
							number.value = Number(code == "V_GEO" ? "geo" : "", record->Values()[k]);
							number.age = now - record->Last();
							number.past.resize(kParts);
							for (const auto &sample : record->Past())
								if (k < sample.values.size() && sample.t >= now - kMinute)
									number.past[PartAt(sample.t, now, kMinute, kParts)] = sample.values[k];
							awareness.fields.push_back(std::move(number));
						}
				}
			}

			static std::string ValueName(const std::string &code, std::size_t k) {
				const auto &names = ValueNames(code);
				return k < names.size() ? names[k] : std::to_string(k + 1);
			}

			static PictureStore::Pointer NewestPicture(Agent &agent, const std::string &camera) {
				try {
					return RecentPictures(agent.Head()).Newest(camera);
				} catch (const std::runtime_error &) { // no camera works
					return nullptr;
				}
			}

			std::vector<Detail> Sensor(Agent &agent, const SensorInfo &sensor, const std::vector<SensorInfo> &all,
			                           bool raw) const {
				const double now = agent.Head().Platform().Time();
				const SensorLine &line = sensor.line;
				std::vector<Detail> rows;
				rows.push_back({"state", Name(line.state) + (line.note.empty() ? "" : ", " + line.note),
				                line.state == SensorLine::State::FAILS});
				if (!line.port.empty())
					rows.push_back({"port", line.port});
				for (std::size_t i = 0; i < sensor.codes.size(); ++i) {
					const ViewRecord *record = sensor.records[i];
					rows.push_back(
					    {"view", sensor.codes[i] + ", " +
					                 (record ? Ago(now - record->Last()) + (record->Rate() ? ", " + Rate(record->Rate()) : "")
					                         : "never")});
					if (!record)
						continue;
					const std::string &code = sensor.codes[i];
					if (code == kImageView) {
						if (const auto picture = NewestPicture(agent, line.name))
							rows.push_back({"picture", std::to_string(picture->width) + "x" + std::to_string(picture->height) +
							                               ", " + std::to_string((picture->data.size() + 999) / 1000) + " KB" +
							                               (picture->data.size() > kMostShown ? ", too large to show" : "")});
					} else if (code == kAudioView) {
						if (const auto wave = waves_.find(line.name); wave != waves_.end())
							rows.push_back({"sound", Decimal(wave->second.Rate(), 0) + " samples/s"});
					} else if (!record->Values().empty() && !raw) { // a display gets them by themselves
						std::vector<std::string> values;
						for (std::size_t k = 0; k < record->Values().size(); ++k)
							values.push_back(ValueName(code, k) + " " +
							                 Number(code == "V_GEO" ? "geo" : "", record->Values()[k]));
						rows.push_back({"values", Join(values)});
					}
				}
				std::vector<std::string> readers;
				const std::vector<ProcessorStatus> processors = agent.Head().Processors();
				for (const ProcessorStatus &processor : processors)
					if (processor.active && Reads(processor, sensor.codes))
						readers.push_back(processor.what.name);
				if (!readers.empty())
					rows.push_back({"read by", Join(readers)});

				std::set<DataKind> kinds;
				for (std::size_t i = 0; i < sensor.codes.size(); ++i)
					if (sensor.records[i])
						kinds.insert(KindOf(sensor.codes[i]));
				AddPrograms(agent, kinds, rows);

				// Fields with the name of the sensor in them are its own. If it has none, those without another one's name may
				// be.
				const Worldview &world = agent.Head().Controller().World();
				std::vector<std::string> own, shared;
				for (const std::string &path : world.PathsWithPrefix("")) {
					const ProcessorStatus *writer = WriterOf(path, processors);
					if (!writer || !Reads(*writer, sensor.codes))
						continue;
					const auto names = [&path](const SensorInfo &s) {
						return ("." + path + ".").find("." + s.line.name + ".") != path.npos;
					};
					if (names(sensor))
						own.push_back(path);
					else if (std::none_of(all.begin(), all.end(), names))
						shared.push_back(path);
				}
				for (const std::string &path : own.empty() ? shared : own)
					rows.push_back({"field",
					                (raw ? AfterName(path, line.name) : path) + "  " + (world.IsFresh(path, now) ? "" : "old: ") +
					                    Text(path, world.Raw(path)->value),
					                !world.IsFresh(path, now)});
				return rows;
			}

			// "light" for "camera.webcam.light": a page has the name of the sensor already, and little room.
			static std::string AfterName(const std::string &path, const std::string &sensor) {
				const std::size_t at = ("." + path).find("." + sensor + ".");
				return at == std::string::npos ? path : path.substr(at + sensor.size() + 1);
			}

			static bool Reads(const ProcessorStatus &processor, const std::vector<std::string> &codes) {
				const auto &views = processor.what.subscriptions;
				return std::any_of(views.begin(), views.end(), [&codes](const std::string &view) {
					return std::find(codes.begin(), codes.end(), view) != codes.end();
				});
			}

			// The fields and groups of fields that a processor can write.
			static std::vector<std::string> Writes(const ProcessorStatus &processor) {
				std::vector<std::string> fields = processor.what.provides;
				for (const auto &offer : processor.what.offers)
					fields.push_back(offer.first);
				for (const auto &optional : processor.what.optional)
					fields.push_back(optional.second);
				return fields;
			}

			// The one that writes a field, preferably one that the robot has. Null for a field that something else writes.
			static const ProcessorStatus *WriterOf(const std::string &path, const std::vector<ProcessorStatus> &processors) {
				const ProcessorStatus *found = nullptr;
				for (const ProcessorStatus &processor : processors)
					for (const std::string &field : Writes(processor))
						if (IsUnder(path, field) && (!found || (processor.active && !found->active)))
							found = &processor;
				return found;
			}

			// What keeps a processor from working.
			static std::string Missing(const ProcessorStatus &processor, const std::set<std::string> &views) {
				const auto &codes = processor.what.subscriptions;
				if (!codes.empty() &&
				    std::none_of(codes.begin(), codes.end(), [&](const auto &c) { return views.count(c) != 0; }))
					return "a sensor for " + Join(codes, " or ");
				return "the field " + Join(processor.what.needs, " and ");
			}

			static Outcome Processors(Agent &agent, const Call &call, bool raw) {
				if (call.args.size() > 1)
					return Result::Error("usage: processors [NAME]");
				const double now = agent.Head().Platform().Time();
				Awareness awareness;
				std::vector<std::vector<std::string>> rows;
				std::size_t active = 0;
				const std::vector<ProcessorStatus> processors = agent.Head().Processors();
				for (const bool working : {true, false})
					for (const ProcessorStatus &processor : processors) {
						if (processor.active != working)
							continue;
						active += working;
						const auto &codes = processor.what.subscriptions;
						ProcessorLine p;
						p.name = processor.what.name;
						p.active = working;
						p.reads = codes.empty() ? Join(processor.what.needs, " ") : Join(codes, " ");
						p.writes = Join(Writes(processor));
						if (processor.last)
							p.age = now - *processor.last;
						p.seconds = processor.seconds;
						// What it waits for is what it reads.
						if (processor.timed && !p.age && !codes.empty())
							p.note = "no view yet";
						std::string note = working ? p.note : "waits";
						if (p.age && p.seconds)
							note = Ago(*p.age) + ", " + Milliseconds(*p.seconds);
						if (!call.args.empty() && p.name == call.args[0])
							return Answer(call, raw, Processor(agent, processor, p, note));
						// Last, because some write many.
						rows.push_back({p.reads, "->", p.name, note, p.writes.empty() ? "" : "-> " + p.writes});
						awareness.processors.push_back(std::move(p));
					}
				if (!call.args.empty())
					return Result::Error("no processor '" + call.args[0] + "'; 'processors' lists them");
				return Answer(call, raw, awareness, rows,
				              std::to_string(active) + " work, " + std::to_string(processors.size() - active) + " wait");
			}

			static std::string Milliseconds(double seconds) { return Decimal(seconds * 1000, 1) + " ms"; }

			static std::vector<Detail> Processor(Agent &agent, const ProcessorStatus &processor, const ProcessorLine &line,
			                                     const std::string &note) {
				std::vector<Detail> rows;
				rows.push_back({"state", !line.active ? "waits for " + Missing(processor, agent.Head().Robot().self.views)
				                                      : "works" + (note.empty() ? "" : ", " + note)});
				if (!processor.what.subscriptions.empty())
					rows.push_back({"views", Join(processor.what.subscriptions)});
				if (!processor.what.needs.empty())
					rows.push_back({"needs", Join(processor.what.needs)});
				if (!line.writes.empty())
					rows.push_back({"writes", line.writes});
				return rows;
			}

			Outcome World(Agent &agent, const Call &call, bool raw) const {
				if (call.args.size() > 1)
					return Result::Error("usage: world [FIELD]");
				const std::string wanted = call.args.empty() ? "" : call.args[0];
				const Worldview &world = agent.Head().Controller().World();
				const double now = agent.Head().Platform().Time();
				const std::vector<ProcessorStatus> processors = agent.Head().Processors();
				if (!wanted.empty() && world.Raw(wanted)) {
					Awareness awareness;
					awareness.details = Field(agent, wanted, processors, raw);
					if (raw)
						AddPast(agent, wanted, awareness);
					std::vector<std::vector<std::string>> rows;
					for (const Detail &detail : awareness.details)
						rows.push_back({detail.name, detail.value});
					return Answer(call, raw, awareness, rows, raw ? Ago(now - world.Raw(wanted)->stamp) : "");
				}

				std::vector<FieldLine> fields;
				int old = 0, unknown = 0;
				for (const std::string &path : world.PathsWithPrefix("")) {
					if (!wanted.empty() && !IsUnder(path, wanted))
						continue;
					const auto entry = *world.Raw(path);
					FieldLine field;
					field.path = path;
					field.age = now - entry.stamp;
					field.old = !world.IsFresh(path, now);
					old += field.old;
					field.value = entry.valid ? Text(path, entry.value) : "not known";
					field.kind = std::holds_alternative<double>(entry.value) ? FieldLine::Kind::NUMBER
					             : std::holds_alternative<bool>(entry.value) ? FieldLine::Kind::FLAG
					                                                         : FieldLine::Kind::TEXT;
					const ProcessorStatus *writer = WriterOf(path, processors);
					field.writer = writer ? writer->what.name : CleanLine(entry.source);
					if (raw)
						field.past = Past(world, path, now, kParts);
					fields.push_back(std::move(field));
				}
				for (const ProcessorStatus &processor : processors)
					for (const std::string &path : Writes(processor))
						if (processor.active && !world.Has(path) && (wanted.empty() || IsUnder(path, wanted))) {
							FieldLine field;
							field.path = path;
							field.value = "not known yet";
							field.writer = processor.what.name;
							fields.push_back(std::move(field));
							++unknown;
						}
				if (fields.empty()) {
					const ProcessorStatus *writer = WriterOf(wanted, processors);
					return Result::Error(writer && !writer->active
					                         ? wanted + " is not known: " + writer->what.name + " waits for " +
					                               Missing(*writer, agent.Head().Robot().self.views)
					                         : "no field '" + wanted + "'; 'world' lists them");
				}
				if (fields.size() == 1 && fields[0].path == wanted)
					return Answer(call, raw, {{"value", fields[0].value}, {"from", fields[0].writer}});
				std::sort(fields.begin(), fields.end(), [](const auto &a, const auto &b) { return a.path < b.path; });
				Awareness awareness;
				std::vector<std::vector<std::string>> rows;
				for (const FieldLine &field : fields)
					rows.push_back(
					    {field.path, field.value, (field.age ? Ago(*field.age) : "") + (field.old ? ", old" : ""), field.writer});
				awareness.fields = std::move(fields);
				return Answer(call, raw, awareness, rows,
				              std::to_string(rows.size()) + (rows.size() == 1 ? " field" : " fields") +
				                  (old ? ", " + std::to_string(old) + " old" : "") +
				                  (unknown ? ", " + std::to_string(unknown) + " not known yet" : ""));
			}

			// Which of the equal parts of the last `seconds` a time is in.
			static std::size_t PartAt(double t, double now, double seconds, int parts) {
				return static_cast<std::size_t>(
				    std::clamp(static_cast<int>(std::floor((t - (now - seconds)) * parts / seconds)), 0, parts - 1));
			}

			// The last minute of a number, or of yes and no, for FieldLine.
			std::vector<std::optional<double>> Past(const Worldview &world, const std::string &path, double now,
			                                        int parts) const {
				const auto *history = world.History(path);
				if (!history)
					return FlagPast(path, now, kMinute, parts);
				std::vector<std::optional<double>> past(static_cast<std::size_t>(parts));
				for (const auto &sample : history->Window(now - kMinute, now))
					past[PartAt(sample.stamp, now, kMinute, parts)] = sample.value;
				return past;
			}

			// Empty for a field that was never yes or no.
			std::vector<std::optional<double>> FlagPast(const std::string &path, double now, double seconds, int parts) const {
				std::vector<std::optional<double>> past;
				const auto *changes = fields_.Changes(path);
				if (!changes)
					return past;
				for (std::size_t i = 0; i < changes->size(); ++i) {
					const auto &change = (*changes)[i];
					if (!change.value || !std::holds_alternative<bool>(*change.value))
						continue;
					past.resize(static_cast<std::size_t>(parts));
					const double end = i + 1 < changes->size() ? (*changes)[i + 1].t : now;
					if (end < now - seconds)
						continue;
					const double value = std::get<bool>(*change.value) ? 1 : 0;
					for (std::size_t k = PartAt(change.t, now, seconds, parts); k <= PartAt(end, now, seconds, parts); ++k)
						past[k] = std::max(past[k].value_or(0), value); // a short yes must not be lost
				}
				return past;
			}

			// "dark: < 10", or the name alone when that is the condition itself.
			static std::string Describe(const FieldWatch &watch) {
				const bool named = watch.name.find(watch.field) == std::string::npos;
				return watch.name + (!named ? "" : ": " + (watch.condition.empty() ? "yes" : watch.condition));
			}

			// For the large graph of a field.
			void AddPast(Agent &agent, const std::string &path, Awareness &awareness) const {
				const Worldview &world = agent.Head().Controller().World();
				const double now = agent.Head().Platform().Time();
				const auto entry = *world.Raw(path);
				if (std::holds_alternative<std::string>(entry.value))
					return;
				FieldLine field;
				field.path = path;
				field.kind = std::holds_alternative<double>(entry.value) ? FieldLine::Kind::NUMBER : FieldLine::Kind::FLAG;
				field.old = !world.IsFresh(path, now);
				field.past = Past(world, path, now, kFineParts);
				awareness.fields.push_back(std::move(field));
				for (const FieldWatch &watch : agent.Watched())
					if (watch.field == path && watch.limit)
						awareness.limits.push_back({*watch.limit, Describe(watch)});
			}

			std::vector<Detail> Field(Agent &agent, const std::string &path, const std::vector<ProcessorStatus> &processors,
			                          bool raw) const {
				const Worldview &world = agent.Head().Controller().World();
				const double now = agent.Head().Platform().Time();
				const auto entry = *world.Raw(path);
				std::vector<Detail> rows;
				rows.push_back({"value", (entry.valid ? Text(path, entry.value) : "not known") + ", " + Ago(now - entry.stamp)});
				const double age = world.MaxAge(path);
				rows.push_back({"old",
				                std::string(world.IsFresh(path, now) ? "" : "yes, ") +
				                    (std::isinf(age) ? "never" : "after " + Number("", age) + " s"),
				                !world.IsFresh(path, now)});
				if (const ProcessorStatus *writer = WriterOf(path, processors))
					rows.push_back({"from", writer->what.name + (writer->what.subscriptions.empty()
					                                                 ? ""
					                                                 : ", reads " + Join(writer->what.subscriptions, " or "))});
				else if (!entry.source.empty())
					rows.push_back({"from", CleanLine(entry.source)});

				std::vector<std::string> watched;
				for (const FieldWatch &watch : agent.Watched())
					if (watch.field == path)
						watched.push_back(Describe(watch));
				if (!watched.empty())
					rows.push_back({"warns", Join(watched)});

				AddPrograms(agent, {DataKind::VALUES}, rows);
				if (const double *number = std::get_if<double>(&entry.value)) {
					if (const auto *history = world.History(path)) {
						const auto past = history->Window(now - kMinute, now);
						if (!past.empty()) {
							const auto range = std::minmax_element(
							    past.begin(), past.end(), [](const auto &a, const auto &b) { return a.value < b.value; });
							rows.push_back({"last minute", Number(path, range.first->value) + " to " +
							                                   Number(path, range.second->value) + Unit(path) + ", " +
							                                   std::to_string(past.size()) +
							                                   (past.size() == 1 ? " value" : " values")});
						}
					}
					rows.push_back({"in a task", "C_m " + path + " lt " + Number(path, *number) + " 0"});
					rows.push_back({"in warn", path + " < " + Number(path, *number)});
				} else if (std::holds_alternative<bool>(entry.value)) {
					const auto [times, seconds] = fields_.TrueBetween(path, now - kMinute, now);
					rows.push_back({"last minute", times ? "yes " + std::to_string(times) + (times == 1 ? " time" : " times") +
					                                           ", " + Decimal(seconds, 1) + " s in all"
					                                     : "never yes"});
					rows.push_back({"in a task", "C_? ?_1/ with ?_1: " + path + " T/"});
					rows.push_back({"in warn", path});
				} else {
					std::vector<Detail> before;
					if (const auto *changes = fields_.Changes(path)) {
						std::vector<std::string> values;
						for (auto change = changes->rbegin();
						     change != changes->rend() && values.size() < (raw ? kMostBefore : 5); ++change)
							if (change->value)
								values.push_back(Text(path, *change->value) + " " + Ago(now - change->t));
						if (!values.empty() && !raw)
							rows.push_back({"before", Join(values)});
						else
							for (const std::string &value : values) // a display has a line for each
								before.push_back({"before", value});
					}
					rows.push_back({"in a task", "not in conditions: they take numbers, and yes or no"});
					rows.insert(rows.end(), before.begin(), before.end());
				}
				return rows;
			}

			ViewRecords views_;
			std::map<std::string, WaveRecord> waves_; // of each microphone
			FieldRecord fields_;
			double built_ = 0; // s, when the tree was
		};
	} // namespace

	std::unique_ptr<Module> MakeWorldModule() {
		return std::make_unique<WorldModule>();
	}
} // namespace bb
