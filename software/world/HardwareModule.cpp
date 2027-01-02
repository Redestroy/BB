// What BB can act with, where it can store things, and how it can communicate. Only reads. WorldModule.cpp is about what it
// senses.
#include <algorithm>
#include <cmath>
#include <deque>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <tuple>

#include "Listing.h"
#include "bb/Agent.h"
#include "bb/DeviceState.h"
#include "bb/Modules.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		using MRS::Device::Capability;
		using MRS::Device::CapabilityKind;
		using MRS::Device::DeviceNode;
		using MRS::Device::NodeKind;
		using State = SensorLine::State;
		namespace fs = std::filesystem;

		constexpr double kMinute = 60;     // s of the past that are kept
		constexpr double kSample = 1;      // s between two samples
		constexpr int kParts = 60;         // of that minute, for a graph
		constexpr double kLow = 0.05;      // of a store, below which little is left
		constexpr double kFolderTime = 10; // s until the files of a folder are counted again
		constexpr int kMostFiles = 20000;  // that are counted

		// What the numbers of an MRS action mean (MRS spec 02 §4).
		std::string ValuesOf(const std::string &code) {
			static const std::map<std::string, std::string> values{
			    {"A_L", "LED mask, colour"},     {"A_TO", "altitude m, climb m/s"},
			    {"A_LD", "descent m/s"},         {"A_HD", "duration s"},
			    {"A_PXY", "x m, y m"},           {"A_PZY", "z m, yaw rad"},
			    {"A_VXY", "vx m/s, vy m/s"},     {"A_VZY", "vz m/s, yaw rad/s"},
			    {"A_MOT", "speed rad/s"},        {"A_CAM", "pictures, interval ms"},
			    {"A_GMB", "pitch rad, yaw rad"}, {"A_REL", "package"},
			};
			const auto found = values.find(code);
			return found == values.end() ? "" : found->second;
		}

		std::string Number(double value) {
			std::string text = Decimal(value, 2);
			text.erase(text.find_last_not_of('0') + 1);
			if (text.back() == '.')
				text.pop_back();
			return text == "-0" ? "0" : text;
		}

		// "-100 to 100, climb up to 2" for min, max and max_climb.
		std::string LimitsOf(const std::map<std::string, double> &limits) {
			std::vector<std::string> texts;
			for (const auto &[key, value] : limits) {
				const bool low = key.compare(0, 3, "min") == 0 && (key.size() == 3 || key[3] == '_');
				const bool high = key.compare(0, 3, "max") == 0 && (key.size() == 3 || key[3] == '_');
				if (!low && !high) {
					texts.push_back(key + " " + Number(value));
					continue;
				}
				const std::string what = key.size() > 4 ? key.substr(4) + " " : "";
				const auto other = limits.find((low ? "max" : "min") + key.substr(3));
				if (other == limits.end())
					texts.push_back(what + (low ? "from " : "up to ") + Number(value));
				else if (low)
					texts.push_back(what + Number(value) + " to " + Number(other->second));
			}
			return Join(texts);
		}

		// "1.6 GB", with the 1000 that disks are sold with.
		std::string Bytes(double bytes) {
			const char *units[] = {"B", "KB", "MB", "GB", "TB"};
			std::size_t unit = 0;
			while (bytes >= 999.5 && unit < 4)
				bytes /= 1000, ++unit;
			return Decimal(bytes, unit && bytes < 99.95 ? 1 : 0) + " " + units[unit];
		}

		std::string Percent(double part) {
			return Decimal(100 * part, 0) + " %";
		}

		// "energy" and "Wh" of "energy_wh": MRS has the unit in the name of a resource.
		std::pair<std::string, std::string> Resource(const std::string &code) {
			const std::size_t at = code.rfind('_');
			if (at == std::string::npos)
				return {code, ""};
			const std::string unit = code.substr(at + 1);
			return {code.substr(0, at), unit == "wh" ? "Wh" : unit == "kb" ? "KB" : unit};
		}

		// The last minute of some numbers of a device.
		class Samples {
		  public:
			struct Sample {
				double t;
				std::vector<std::optional<double>> values;
			};
			void Add(double t, std::vector<std::optional<double>> values) {
				samples_.push_back({t, std::move(values)});
				while (samples_.front().t < t - kMinute - 2 * kSample)
					samples_.pop_front();
			}
			// In kParts equal parts, as in FieldLine.
			std::vector<std::optional<double>> Values(std::size_t which, double now) const {
				std::vector<std::optional<double>> past(kParts);
				for (const Sample &sample : samples_)
					if (const auto part = PartAt(sample.t, now))
						past[*part] = sample.values[which];
				return past;
			}
			// The same for how much a counter rose in a second.
			std::vector<std::optional<double>> Rates(std::size_t which, double now) const {
				std::vector<std::optional<double>> past(kParts);
				for (std::size_t i = 1; i < samples_.size(); ++i)
					if (const auto part = PartAt(samples_[i].t, now))
						past[*part] = RateAt(which, i);
				return past;
			}
			std::optional<double> Rate(std::size_t which) const {
				return samples_.size() < 2 ? std::nullopt : RateAt(which, samples_.size() - 1);
			}

		  private:
			static std::optional<std::size_t> PartAt(double t, double now) {
				const double part = std::floor((t - (now - kMinute)) * kParts / kMinute);
				if (part < 0)
					return std::nullopt;
				return std::min(static_cast<std::size_t>(part), static_cast<std::size_t>(kParts - 1));
			}
			std::optional<double> RateAt(std::size_t which, std::size_t i) const {
				const auto &before = samples_[i - 1].values[which], &after = samples_[i].values[which];
				if (!before || !after || *after < *before) // it started again
					return std::nullopt;
				return (*after - *before) / (samples_[i].t - samples_[i - 1].t);
			}
			std::deque<Sample> samples_;
		};

		class HardwareModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				const auto add = [&agent](const std::string &name, const std::string &help, auto run) {
					agent.Commands().Add({name, "[NAME]", help, [run](const Call &call) { return run(call, false); }, true});
					Command raw{name + " raw", "[NAME]", "the same for programs, such as the display",
					            [run](const Call &call) { return run(call, true); }, true};
					raw.quiet = true;
					agent.Commands().Add(std::move(raw));
				};
				add("actuators", "lists what BB can act with: the actions, their range and the controller",
				    [&agent](const Call &call, bool raw) { return Actuators(agent, call, raw); });
				add("storage", "lists where BB can store things, and how much is left",
				    [this, &agent](const Call &call, bool raw) { return Storage(agent, call, raw); });
				add("communication", "lists what BB can communicate with, and how much goes over it",
				    [this, &agent](const Call &call, bool raw) { return Communication(agent, call, raw); });
			}

			void OnHeadRebuilt(Agent &) override { samples_.clear(); }

			void Tick(Agent &agent, double t) override {
				if (t < next_)
					return;
				next_ = t + kSample;
				for (const DeviceNode *node : agent.Head().Robot().tree.Nodes()) {
					if (!node->Available())
						continue;
					if (const auto *link = dynamic_cast<const LinkState *>(node)) {
						const LinkState::Reading now = link->Read();
						samples_[node->Name()].Add(t, {now.received, now.sent});
					} else if (const auto *storage = dynamic_cast<const StorageState *>(node)) {
						const auto amount = storage->Read();
						samples_[node->Name()].Add(t, {amount ? std::optional<double>(amount->left) : std::nullopt});
					}
				}
			}

		  private:
			static std::vector<const DeviceNode *> NodesOf(Agent &agent, NodeKind kind) {
				std::vector<const DeviceNode *> nodes;
				for (const DeviceNode *node : agent.Head().Robot().tree.Nodes())
					if (node->Kind() == kind)
						nodes.push_back(node);
				return nodes;
			}

			static std::string Port(Agent &agent, const DeviceNode &node) {
				for (const DeviceStatus &device : agent.State().devices)
					if (device.name == node.LocalName())
						return device.detail;
				return "";
			}

			static std::string Fault(const DeviceNode &node) {
				return node.GetParams().Has("address") ? "nothing connected" : node.FaultReason();
			}

			static std::string Count(std::size_t count, const std::string &one, const std::string &many, std::size_t fail) {
				return std::to_string(count) + " " + (count == 1 ? one : many) +
				       (fail ? ", " + std::to_string(fail) + " fail" : "");
			}

			template <class Line> static std::size_t Failing(const std::vector<Line> &lines) {
				return static_cast<std::size_t>(
				    std::count_if(lines.begin(), lines.end(), [](const Line &l) { return l.state == State::FAILS; }));
			}

			static Outcome Details(const Call &call, bool raw, std::vector<Detail> details, std::vector<FieldLine> fields = {}) {
				Awareness awareness;
				awareness.details = std::move(details);
				awareness.fields = std::move(fields);
				std::vector<std::vector<std::string>> rows;
				for (const Detail &detail : awareness.details)
					rows.push_back({detail.name, detail.value});
				for (const FieldLine &field : awareness.fields)
					rows.push_back({field.path, field.value});
				return Answer(call, raw, awareness, rows);
			}

			// ---- Actuators

			static std::vector<ActionLine> ActionsOf(const DeviceNode &node) {
				std::vector<ActionLine> lines;
				const auto *own = dynamic_cast<const ActuatorState *>(&node);
				try {
					if (own)
						for (const ActuatorAction &action : own->Actions())
							lines.push_back({action.name, action.range});
				} catch (const std::runtime_error &e) { // a mistake in a config file is no reason to show nothing
					lines.push_back({"-", e.what()});
				}
				for (const Capability &capability : node.Capabilities()) {
					const auto same = [&](const ActionLine &l) { return l.name.substr(0, l.name.find(' ')) == capability.code; };
					if (capability.kind != CapabilityKind::Action || std::any_of(lines.begin(), lines.end(), same))
						continue;
					const auto info = MRS::Device::FindAction(capability.code);
					const std::string values = ValuesOf(capability.code), limits = LimitsOf(capability.limits);
					lines.push_back({capability.code + (info ? std::string(" ") + info->name : ""),
					                 values + (values.empty() || limits.empty() ? "" : "; ") + limits});
				}
				return lines;
			}

			// What gives an actuator its orders: another actuator that works through it, such as a flight controller for its
			// motors, a driver, or else the robot controller, which does the actions of tasks.
			static std::string ControllerOf(Agent &agent, const DeviceNode &node) {
				for (const DeviceNode *other : NodesOf(agent, NodeKind::Actuator)) {
					const auto driven = other->DependsOn();
					if (std::find(driven.begin(), driven.end(), &node) != driven.end())
						return other->LocalName();
				}
				const auto *own = dynamic_cast<const ActuatorState *>(&node);
				const std::string controller = own ? own->Controller() : "";
				return controller.empty() ? "robot controller" : controller;
			}

			static Outcome Actuators(Agent &agent, const Call &call, bool raw) {
				if (call.args.size() > 1)
					return Result::Error("usage: actuators [NAME]");
				Awareness awareness;
				std::vector<std::vector<std::string>> rows;
				const std::vector<const DeviceNode *> nodes = NodesOf(agent, NodeKind::Actuator);
				for (const DeviceNode *node : nodes) {
					ActuatorLine line;
					line.name = node->LocalName();
					line.port = Port(agent, *node);
					line.actions = ActionsOf(*node);
					line.controller = ControllerOf(agent, *node);
					line.state = node->Available() ? State::WORKS : State::FAILS;
					const auto *own = dynamic_cast<const ActuatorState *>(node);
					line.note = !node->Available() ? Fault(*node) : own ? own->Busy() : "";
					if (!call.args.empty() && line.name == call.args[0])
						return Details(call, raw, Actuator(*node, line));
					const std::string state = !node->Available() ? "fails" : line.note.empty() ? "ready" : "busy";
					if (line.actions.empty())
						rows.push_back({line.name, state, line.controller, "-", line.note});
					for (std::size_t i = 0; i < line.actions.size(); ++i)
						rows.push_back({i ? "" : line.name, i ? "" : state, i ? "" : line.controller, line.actions[i].name,
						                line.actions[i].range});
					awareness.actuators.push_back(std::move(line));
				}
				if (!call.args.empty())
					return Result::Error("no actuator '" + call.args[0] + "'; 'actuators' lists them");
				return Answer(call, raw, awareness, rows,
				              Count(nodes.size(), "actuator", "actuators", Failing(awareness.actuators)));
			}

			static std::vector<Detail> Actuator(const DeviceNode &node, const ActuatorLine &line) {
				std::vector<Detail> rows;
				const bool fails = line.state == State::FAILS;
				rows.push_back({"state",
				                fails               ? "fails, " + line.note
				                : line.note.empty() ? "ready"
				                                    : "busy, " + line.note,
				                fails});
				if (!line.port.empty())
					rows.push_back({"port", line.port});
				rows.push_back({"controller", line.controller});
				std::vector<std::string> driven;
				for (const DeviceNode *other : node.DependsOn())
					driven.push_back(other->LocalName());
				if (!driven.empty())
					rows.push_back({"controls", Join(driven)});
				for (const ActionLine &action : line.actions) {
					rows.push_back({"action", action.name});
					if (!action.range.empty())
						rows.push_back({"range", action.range});
				}
				if (line.actions.empty())
					rows.push_back({"action", "none: BB has no driver for it yet"});
				return rows;
			}

			// ---- Storage

			static StorageLine StorageOf(Agent &agent, const DeviceNode &node) {
				StorageLine line;
				line.name = node.LocalName();
				line.port = Port(agent, node);
				std::optional<double> capacity;
				std::string unit;
				for (const Capability &capability : node.Capabilities())
					if (capability.kind == CapabilityKind::Capacity && line.holds.empty()) {
						std::tie(line.holds, unit) = Resource(capability.code);
						capacity = capability.capacity;
					}
				if (!node.Available()) {
					line.state = State::FAILS;
					line.note = Fault(node);
					return line;
				}
				if (capacity)
					line.size = unit == "KB" ? Bytes(*capacity * 1024) : Number(*capacity) + (unit.empty() ? "" : " " + unit);
				std::optional<double> left; // the part of it
				if (const auto *own = dynamic_cast<const StorageState *>(&node)) {
					line.note = own->Note();
					if (const auto amount = own->Read(); amount && amount->size > 0) {
						line.size = Bytes(amount->size);
						line.left = Bytes(amount->left);
						left = amount->left / amount->size;
					}
				} else if (line.holds == "energy" && capacity) { // a battery of MRS tells by a view
					const auto &world = agent.Head().Controller().World();
					const auto entry = world.Raw("battery.remaining");
					if (const double *part = entry ? std::get_if<double>(&entry->value) : nullptr;
					    part && world.IsFresh("battery.remaining", agent.Head().Platform().Time())) {
						left = *part;
						line.left = Number(*part * *capacity) + " " + unit;
					}
				}
				if (left) {
					line.state = State::WORKS;
					line.used = std::clamp(1 - *left, 0.0, 1.0);
					line.low = *left < kLow;
				}
				return line;
			}

			Outcome Storage(Agent &agent, const Call &call, bool raw) {
				if (call.args.size() > 1)
					return Result::Error("usage: storage [NAME]");
				Awareness awareness;
				std::vector<std::vector<std::string>> rows;
				for (const DeviceNode *node : NodesOf(agent, NodeKind::Storage)) {
					StorageLine line = StorageOf(agent, *node);
					if (!call.args.empty() && line.name == call.args[0])
						return Details(call, raw, Store(agent, *node, line), LeftOf(agent, *node, line));
					rows.push_back({line.name, line.holds.empty() ? "-" : line.holds, line.size.empty() ? "-" : line.size,
					                line.left.empty() ? "-" : line.left + " left",
					                line.used ? Percent(*line.used) + " used" : "-", line.low ? "little is left" : line.note});
					awareness.storage.push_back(std::move(line));
				}
				if (!call.args.empty())
					return Result::Error("no storage '" + call.args[0] + "'; 'storage' lists them");
				return Answer(call, raw, awareness, rows,
				              Count(rows.size(), "storage device", "storage devices", Failing(awareness.storage)));
			}

			std::vector<Detail> Store(Agent &agent, const DeviceNode &node, const StorageLine &line) {
				std::vector<Detail> rows;
				const bool fails = line.state == State::FAILS;
				rows.push_back({"state",
				                (fails                        ? "fails"
				                 : line.low                   ? "little is left"
				                 : line.state == State::WORKS ? "works"
				                                              : "waits") +
				                    (line.note.empty() ? "" : ", " + line.note),
				                fails || line.low});
				if (!line.port.empty())
					rows.push_back({"port", line.port});
				if (!line.size.empty())
					rows.push_back({"size", line.size});
				if (line.used)
					rows.push_back({"used", Percent(*line.used)});
				for (const Capability &capability : node.Capabilities())
					if (capability.kind == CapabilityKind::Capacity)
						rows.push_back({"in MRS", capability.code + " " + Number(capability.capacity)});
				if (node.TypeKey() == "storage.disk") {
					rows.push_back({"photos", FilesIn(agent, agent.PhotosFolder())});
					rows.push_back({"assets", FilesIn(agent, agent.Path("assets/"))});
				}
				return rows;
			}

			// What is left, with its last minute.
			std::vector<FieldLine> LeftOf(Agent &agent, const DeviceNode &node, const StorageLine &line) const {
				if (line.left.empty())
					return {};
				FieldLine left;
				left.kind = FieldLine::Kind::NUMBER;
				left.path = "left";
				left.value = line.left;
				if (const auto found = samples_.find(node.Name()); found != samples_.end())
					left.past = found->second.Values(0, agent.Head().Platform().Time());
				return {left};
			}

			// "12 files, 3.4 MB". Counted now and then only, because a page asks twice a second.
			std::string FilesIn(Agent &agent, const std::string &folder) {
				const double now = agent.Head().Platform().Time();
				auto &[time, text] = folders_[folder];
				if (!text.empty() && now - time < kFolderTime)
					return text;
				time = now;
				double bytes = 0;
				int files = 0;
				std::error_code error;
				for (fs::recursive_directory_iterator at(folder, fs::directory_options::skip_permission_denied, error), end;
				     !error && at != end && files < kMostFiles; at.increment(error)) {
					std::error_code gone; // such as a file that was deleted just now
					if (at->is_symlink(gone) || !at->is_regular_file(gone))
						continue;
					const auto size = at->file_size(gone);
					if (!gone)
						bytes += static_cast<double>(size), ++files;
				}
				return text = files ? std::string(files == kMostFiles ? "more than " : "") + std::to_string(files) +
				                          (files == 1 ? " file, " : " files, ") + Bytes(bytes)
				                    : "no files";
			}

			// ---- Communication

			Outcome Communication(Agent &agent, const Call &call, bool raw) const {
				if (call.args.size() > 1)
					return Result::Error("usage: communication [NAME]");
				const double now = agent.Head().Platform().Time();
				Awareness awareness;
				std::vector<std::vector<std::string>> rows;
				for (const DeviceNode *node : NodesOf(agent, NodeKind::Communication)) {
					LinkLine line;
					line.name = node->LocalName();
					line.port = Port(agent, *node);
					line.traffic.kind = FieldLine::Kind::NUMBER;
					LinkState::Reading reading;
					const auto *own = dynamic_cast<const LinkState *>(node);
					const auto samples = samples_.find(node->Name());
					std::vector<FieldLine> traffic;
					if (!node->Available()) {
						line.state = State::FAILS;
						line.note = Fault(*node);
					} else if (!own) { // one of MRS, such as a radio
						line.state = State::WORKS;
					} else {
						reading = own->Read();
						line.state = reading.up ? State::WORKS : State::WAITS;
						line.note = reading.note;
						if (reading.up)
							line.link = reading.speed ? Number(*reading.speed) + " Mbit/s" : "up";
						else if (reading.received)
							line.link = "down";
						if (samples != samples_.end()) {
							const auto rate = [&](std::size_t which, const std::string &name) {
								const auto value = samples->second.Rate(which);
								FieldLine field;
								field.kind = FieldLine::Kind::NUMBER;
								field.path = name;
								field.value = value ? Bytes(*value) + "/s" : "-";
								field.past = samples->second.Rates(which, now);
								return field;
							};
							if (reading.received || reading.sent) {
								traffic = {rate(0, "receives"), rate(1, "sends")};
								line.received = traffic[0].value;
								line.sent = traffic[1].value;
								line.traffic.past = traffic[0].past;
								for (std::size_t i = 0; i < line.traffic.past.size(); ++i)
									if (const auto &sent = traffic[1].past[i])
										line.traffic.past[i] = line.traffic.past[i].value_or(0) + *sent;
							}
						}
					}
					if (!call.args.empty() && line.name == call.args[0])
						return Details(call, raw, Link(*node, line, reading), traffic);
					const auto or_none = [](const std::string &text) { return text.empty() ? "-" : text; };
					rows.push_back({line.name, Name(line.state), or_none(line.port), or_none(line.link),
					                line.received.empty() ? "-" : "receives " + line.received,
					                line.sent.empty() ? "-" : "sends " + line.sent, line.note});
					awareness.links.push_back(std::move(line));
				}
				if (!call.args.empty())
					return Result::Error("no communication device '" + call.args[0] + "'; 'communication' lists them");
				return Answer(call, raw, awareness, rows,
				              Count(rows.size(), "communication device", "communication devices", Failing(awareness.links)));
			}

			static std::vector<Detail> Link(const DeviceNode &node, const LinkLine &line, const LinkState::Reading &reading) {
				std::vector<Detail> rows;
				rows.push_back(
				    {"state", Name(line.state) + (line.note.empty() ? "" : ", " + line.note), line.state == State::FAILS});
				if (!line.port.empty())
					rows.push_back({"port", line.port});
				if (reading.speed)
					rows.push_back({"speed", line.link});
				if (!reading.addresses.empty())
					rows.push_back({"address", Join(reading.addresses)});
				std::vector<std::string> modes;
				for (const Capability &capability : node.Capabilities())
					if (capability.kind == CapabilityKind::Message) {
						const std::string limits = LimitsOf(capability.limits);
						modes.push_back(capability.code + (limits.empty() ? "" : " (" + limits + ")"));
					}
				rows.push_back({"robots", modes.empty() ? "BB sends no messages to other robots over it yet" : Join(modes)});
				if (reading.received)
					rows.push_back({"received", Bytes(*reading.received) + " since it was started"});
				if (reading.sent)
					rows.push_back({"sent", Bytes(*reading.sent) + " since it was started"});
				return rows;
			}

			std::map<std::string, Samples> samples_; // by the full name of the device
			std::map<std::string, std::pair<double, std::string>> folders_;
			double next_ = 0;
		};
	} // namespace

	std::unique_ptr<Module> MakeHardwareModule() {
		return std::make_unique<HardwareModule>();
	}
} // namespace bb
