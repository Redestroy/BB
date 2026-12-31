// What BB is aware of: its sensors, the view processors, and the fields of its world. Only reads.
#include <algorithm>
#include <cmath>
#include <functional>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>

#include "Records.h"
#include "bb/Agent.h"
#include "bb/Audio.h"
#include "bb/Camera.h"
#include "bb/Modules.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		using MRS::Device::CapabilityKind;
		using MRS::Device::DeviceNode;
		using MRS::Environment::FieldValue;
		using MRS::Environment::View;
		using MRS::Environment::Worldview;

		constexpr double kStart = 10;  // s that a sensor may take until its first view
		constexpr double kMinute = 60; // s of the past that are shown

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

		struct SensorInfo {
			enum class State { WORKS, FAILS, WAITS } state = State::WAITS;
			std::string name;
			std::string note; // why it does not work or gives nothing
			std::vector<std::string> codes;
			std::vector<const ViewRecord *> records; // of these codes; null where no view came yet
		};

		class WorldModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				agent.Head().SetViewListener(
				    [this](const View &view, double t) { views_[{view.source, view.code}].Add(view, t, PrintOf(view)); });
				agent.Commands().Add({"sensors", "[NAME]", "lists the sensors and whether they work, or tells more about one",
				                      [this, &agent](const Call &call) { return Sensors(agent, call); }, true});
				agent.Commands().Add({"processors", "", "lists what turns the views of the sensors into world fields",
				                      [&agent](const Call &call) { return Processors(agent, call); }, true});
				agent.Commands().Add({"world", "[FIELD]",
				                      "lists the world fields, which tasks and 'warn' can use, or tells more about one",
				                      [this, &agent](const Call &call) { return World(agent, call); }, true});
			}

			void OnHeadRebuilt(Agent &agent) override {
				views_.clear();
				fields_.Clear();
				built_ = agent.Head().Platform().Time();
			}

			void Tick(Agent &agent, double t) override { fields_.Update(agent.Head().Controller().World(), t); }

		  private:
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
					info.name = node->LocalName();
					sensors.push_back(std::move(info));
				}
				auto sensor = sensors.begin();
				for (const DeviceNode *node : agent.Head().Robot().tree.Nodes())
					if (sensor != sensors.end() && node->LocalName() == sensor->name)
						Judge(*node, givers, now, *sensor++);
				return sensors;
			}

			void Judge(const DeviceNode &node, const std::map<std::string, int> &givers, double now, SensorInfo &info) const {
				using State = SensorInfo::State;
				for (const std::string &code : info.codes) {
					auto found = views_.find({info.name, code});
					// Most sensors of MRS do not put their name on a view. That does not matter when no other gives such views.
					if (found == views_.end() && givers.at(code) == 1)
						found = views_.find({"", code});
					info.records.push_back(found == views_.end() ? nullptr : &found->second);
				}
				const auto *own = dynamic_cast<const SensorState *>(&node);
				const auto fail = [&info](const std::string &why) {
					info.state = State::FAILS;
					info.note = why;
				};
				if (!node.Available())
					return fail(node.GetParams().Has("address") ? "nothing connected" : node.FaultReason());
				if (own && !own->Unused().empty()) {
					info.note = own->Unused();
					return;
				}
				if (own && !own->Problem().empty())
					return fail(own->Problem());
				if (info.codes.empty()) {
					info.note = "BB reads nothing from it yet";
					return;
				}
				bool any = false;
				for (const ViewRecord *record : info.records) {
					if (!record)
						continue;
					any = true;
					if (record->Late(now))
						return fail("late: it gave views regularly, and has stopped");
					if (const auto since = record->StuckSince(now))
						return fail("stuck: nothing in its views has changed for " + Decimal(now - *since, 0) + " s");
				}
				if (!any && now - built_ > kStart)
					return fail("it has given no view yet");
				if (any)
					info.state = State::WORKS;
				else
					info.note = "starts";
			}

			static std::string Port(Agent &agent, const std::string &name) {
				for (const DeviceStatus &device : agent.State().devices)
					if (device.name == name)
						return device.detail;
				return "";
			}

			static const char *Name(SensorInfo::State state) {
				return state == SensorInfo::State::WORKS ? "works" : state == SensorInfo::State::FAILS ? "fails" : "waits";
			}

			static std::string Rate(const ViewRecord *record) {
				const auto rate = record ? record->Rate() : std::nullopt;
				return rate ? Decimal(*rate, *rate < 10 ? 1 : 0) + "/s" : "-";
			}

			static std::string Last(const ViewRecord *record, double now) { return record ? Ago(now - record->Last()) : "never"; }

			Outcome Sensors(Agent &agent, const Call &call) const {
				if (call.args.size() > 1)
					return Result::Error("usage: sensors [NAME]");
				const double now = agent.Head().Platform().Time();
				const std::vector<SensorInfo> sensors = FindSensors(agent);
				if (!call.args.empty()) {
					for (const SensorInfo &sensor : sensors)
						if (sensor.name == call.args[0])
							return Sensor(agent, call, sensor, sensors);
					return Result::Error("no sensor '" + call.args[0] + "'; 'sensors' lists them");
				}
				std::vector<std::vector<std::string>> rows;
				std::map<SensorInfo::State, int> count;
				for (const SensorInfo &sensor : sensors) {
					++count[sensor.state];
					const ViewRecord *newest = nullptr;
					for (const ViewRecord *record : sensor.records)
						if (record && (!newest || record->Last() > newest->Last()))
							newest = record;
					rows.push_back({sensor.name, Name(sensor.state), sensor.codes.empty() ? "-" : Join(sensor.codes, " "),
					                Rate(sensor.state == SensorInfo::State::WORKS ? newest : nullptr), Last(newest, now),
					                sensor.note});
				}
				PrintTable(rows, call.print);
				return Result::Ok(std::to_string(sensors.size()) + (sensors.size() == 1 ? " sensor, " : " sensors, ") +
				                  std::to_string(count[SensorInfo::State::WORKS]) + " work, " +
				                  std::to_string(count[SensorInfo::State::FAILS]) + " fail");
			}

			static Outcome Sensor(Agent &agent, const Call &call, const SensorInfo &sensor, const std::vector<SensorInfo> &all) {
				const double now = agent.Head().Platform().Time();
				std::vector<std::vector<std::string>> rows;
				rows.push_back({"state", Name(sensor.state) + (sensor.note.empty() ? "" : ", " + sensor.note)});
				if (const std::string port = Port(agent, sensor.name); !port.empty())
					rows.push_back({"port", port});
				for (std::size_t i = 0; i < sensor.codes.size(); ++i) {
					const ViewRecord *record = sensor.records[i];
					rows.push_back({"view", sensor.codes[i] + ", " + Last(record, now) +
					                            (record && record->Rate() ? ", " + Rate(record) : "")});
					if (record && !record->Values().empty()) {
						std::vector<std::string> values;
						for (const double value : record->Values())
							values.push_back(Number("", value));
						rows.push_back({"values", Join(values, " ")});
					}
				}
				std::vector<std::string> readers;
				const std::vector<ProcessorStatus> processors = agent.Head().Processors();
				for (const ProcessorStatus &processor : processors)
					if (processor.active && Reads(processor, sensor.codes))
						readers.push_back(processor.what.name);
				if (!readers.empty())
					rows.push_back({"read by", Join(readers)});

				// Fields with the name of the sensor in them are its own. If it has none, those without another one's name may
				// be.
				const Worldview &world = agent.Head().Controller().World();
				std::vector<std::string> own, shared;
				for (const std::string &path : world.PathsWithPrefix("")) {
					const ProcessorStatus *writer = WriterOf(path, processors);
					if (!writer || !Reads(*writer, sensor.codes))
						continue;
					const auto names = [&path](const SensorInfo &s) {
						return ("." + path + ".").find("." + s.name + ".") != path.npos;
					};
					if (names(sensor))
						own.push_back(path);
					else if (std::none_of(all.begin(), all.end(), names))
						shared.push_back(path);
				}
				for (const std::string &path : own.empty() ? shared : own)
					rows.push_back(
					    {"field", path + "  " + (world.IsFresh(path, now) ? "" : "old: ") + Text(path, world.Raw(path)->value)});
				PrintTable(rows, call.print);
				return Result::Ok();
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

			static Outcome Processors(Agent &agent, const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: processors");
				const double now = agent.Head().Platform().Time();
				std::vector<std::vector<std::string>> rows;
				std::size_t active = 0;
				const std::vector<ProcessorStatus> processors = agent.Head().Processors();
				for (const bool working : {true, false})
					for (const ProcessorStatus &processor : processors) {
						if (processor.active != working)
							continue;
						active += working;
						const auto &codes = processor.what.subscriptions;
						const std::vector<std::string> writes = Writes(processor);
						// What it waits for is what it reads.
						std::string note = working ? codes.empty() ? "" : "no view yet" : "waits";
						if (processor.seconds)
							note = Ago(now - *processor.last) + ", " + Decimal(*processor.seconds * 1000, 1) + " ms";
						// Last, because some write many.
						rows.push_back({codes.empty() ? Join(processor.what.needs, " ") : Join(codes, " "), "->",
						                processor.what.name, note, writes.empty() ? "" : "-> " + Join(writes)});
					}
				PrintTable(rows, call.print);
				return Result::Ok(std::to_string(active) + " work, " + std::to_string(processors.size() - active) + " wait");
			}

			Outcome World(Agent &agent, const Call &call) const {
				if (call.args.size() > 1)
					return Result::Error("usage: world [FIELD]");
				const std::string wanted = call.args.empty() ? "" : call.args[0];
				const Worldview &world = agent.Head().Controller().World();
				const double now = agent.Head().Platform().Time();
				const std::vector<ProcessorStatus> processors = agent.Head().Processors();
				if (!wanted.empty() && world.Raw(wanted))
					return Field(agent, call, wanted, processors);

				std::vector<std::vector<std::string>> rows;
				int old = 0, unknown = 0;
				for (const std::string &path : world.PathsWithPrefix("")) {
					if (!wanted.empty() && !IsUnder(path, wanted))
						continue;
					const auto entry = *world.Raw(path);
					const bool fresh = world.IsFresh(path, now);
					old += !fresh;
					const ProcessorStatus *writer = WriterOf(path, processors);
					rows.push_back({path, entry.valid ? Text(path, entry.value) : "not known",
					                Ago(now - entry.stamp) + (fresh ? "" : ", old"),
					                writer ? writer->what.name : CleanLine(entry.source)});
				}
				for (const ProcessorStatus &processor : processors)
					for (const std::string &field : Writes(processor))
						if (processor.active && !world.Has(field) && (wanted.empty() || IsUnder(field, wanted))) {
							rows.push_back({field, "not known yet", "", processor.what.name});
							++unknown;
						}
				if (rows.empty()) {
					const ProcessorStatus *writer = WriterOf(wanted, processors);
					return Result::Error(writer && !writer->active
					                         ? wanted + " is not known: " + writer->what.name + " waits for " +
					                               Missing(*writer, agent.Head().Robot().self.views)
					                         : "no field '" + wanted + "'; 'world' lists them");
				}
				std::sort(rows.begin(), rows.end());
				PrintTable(rows, call.print);
				return Result::Ok(std::to_string(rows.size()) + (rows.size() == 1 ? " field" : " fields") +
				                  (old ? ", " + std::to_string(old) + " old" : "") +
				                  (unknown ? ", " + std::to_string(unknown) + " not known yet" : ""));
			}

			Outcome Field(Agent &agent, const Call &call, const std::string &path,
			              const std::vector<ProcessorStatus> &processors) const {
				const Worldview &world = agent.Head().Controller().World();
				const double now = agent.Head().Platform().Time();
				const auto entry = *world.Raw(path);
				std::vector<std::vector<std::string>> rows;
				rows.push_back({"value", (entry.valid ? Text(path, entry.value) : "not known") + ", " + Ago(now - entry.stamp)});
				const double age = world.MaxAge(path);
				rows.push_back({"old", std::string(world.IsFresh(path, now) ? "" : "yes, ") +
				                           (std::isinf(age) ? "never" : "after " + Number("", age) + " s")});
				if (const ProcessorStatus *writer = WriterOf(path, processors))
					rows.push_back({"from", writer->what.name + (writer->what.subscriptions.empty()
					                                                 ? ""
					                                                 : ", reads " + Join(writer->what.subscriptions, " or "))});
				else if (!entry.source.empty())
					rows.push_back({"from", CleanLine(entry.source)});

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
					if (const auto *changes = fields_.Changes(path)) {
						std::vector<std::string> values;
						for (auto change = changes->rbegin(); change != changes->rend() && values.size() < 5; ++change)
							if (change->value)
								values.push_back(Text(path, *change->value) + " " + Ago(now - change->t));
						if (!values.empty())
							rows.push_back({"before", Join(values)});
					}
					rows.push_back({"in a task", "not in conditions: they take numbers, and yes or no"});
				}
				PrintTable(rows, call.print);
				return Result::Ok();
			}

			ViewRecords views_;
			FieldRecord fields_;
			double built_ = 0; // s, when the tree was
		};
	} // namespace

	std::unique_ptr<Module> MakeWorldModule() {
		return std::make_unique<WorldModule>();
	}
} // namespace bb
