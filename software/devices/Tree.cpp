#include "Tree.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <stdexcept>

#include "Linux.h"
#include "bb/Devices.h"
#include <mrs/BuildError.h>
#include <mrs/device/DeviceNode.h>
#include <mrs/protocol/Parser.h>
#include <mrs/protocol/Writer.h>

namespace bb {
	namespace {
		using namespace MRS::Device;
		using MRS::Port::PortType;
		using MRS::Protocol::Field;
		using MRS::Protocol::FieldType;
		using MRS::Protocol::Record;

		// ---- Node types

		std::string Join(const std::vector<std::string> &words) {
			std::string text;
			for (const std::string &word : words)
				text += (text.empty() ? "" : ", ") + word;
			return text;
		}

		// A node at a scanned port, on any of the MRS node classes. Several nodes may share a port.
		template <class Base> class PartNode : public Base {
		  protected:
			void OnConfigure() override {
				const Params &params = this->GetParams();
				const auto type = PortType::FromName(params.Text("port"));
				if (!type)
					throw MRS::BuildError("needs a parameter `port`");
				this->DeclarePort("port", *type, params.Text("address"), false);
			}
		};
		struct InputNode : PartNode<Sensor> {
			void Sample(double, std::vector<MRS::Environment::View> &) override {}
		};
		// The screen BB runs on: BB's display program shows the text.
		class ScreenNode : public PartNode<PixelDisplayNode> {
		  public:
			explicit ScreenNode(const PartContext &context) : context_(context) {}
			void ShowText(const std::string &text) override { context_.show(text); }
			int Width() const override { return Size().first; }
			int Height() const override { return Size().second; }
			std::vector<ActuatorAction> Actions() const override {
				const std::string size = GetParams().Text("size");
				return {{"show TEXT", size.empty() ? "any text" : "any text, on " + size + " pixels"},
				        {"emote FACE", Join(context_.faces())}};
			}
			std::string Controller() const override { return "bb-display"; }

		  private:
			std::pair<int, int> Size() const {
				std::pair<int, int> size;
				if (std::sscanf(GetParams().Text("size").c_str(), "%dx%d", &size.first, &size.second) != 2)
					return {};
				return size;
			}
			const PartContext context_;
		};
		class LinuxSpeakerNode : public PartNode<SpeakerNode> {
		  public:
			explicit LinuxSpeakerNode(const PartContext &context) : context_(context) {}
			std::vector<ActuatorAction> Actions() const override {
				const std::string format = SoundFormat(context_.root, GetParams().Text("device"));
				return {{"play FILE", Join(context_.sound_files()) + (format.empty() ? "" : "; " + format)}};
			}
			std::string Controller() const override { return "ALSA"; }
			std::string Busy() const override {
				return IsPlaying(context_.root, GetParams().Text("device")) ? "plays a sound" : "";
			}

		  private:
			const PartContext context_;
		};

		// Capacities in MRS are in the unit of their name, such as `memory_kb`.
		Capability Kilobytes(const std::string &name, double bytes) {
			return Capability::Store(name, std::floor(bytes / 1024));
		}

		class MemoryNode : public StorageDevice, public StorageState {
		  public:
			explicit MemoryNode(std::string root) : root_(std::move(root)) {}
			std::optional<Amount> Read() const override { return ReadMemory(root_); }

		  protected:
			void OnConfigure() override {
				if (const auto amount = Read())
					Declare(Kilobytes("memory_kb", amount->size));
			}

		  private:
			const std::string root_;
		};
		// The disk that Linux runs from. On the Jetson it is the SD card.
		class SystemDiskNode : public StorageDevice, public StorageState {
		  public:
			std::optional<Amount> Read() const override { return ReadFileSystem("/"); }

		  protected:
			void OnConfigure() override {
				if (const auto amount = Read())
					Declare(Kilobytes("disk_kb", amount->size));
			}
		};
		// A disk that is plugged in, such as a USB stick.
		class DiskNode : public PartNode<StorageDevice>, public StorageState {
		  public:
			explicit DiskNode(std::string root) : root_(std::move(root)) {}
			std::optional<Amount> Read() const override {
				const std::string folder = Folder();
				return folder.empty() ? std::nullopt : ReadFileSystem(folder);
			}
			std::string Note() const override {
				const std::string folder = Folder();
				return folder.empty() ? "not mounted, so BB cannot use it" : "mounted at " + folder;
			}

		  protected:
			void OnConfigure() override {
				PartNode<StorageDevice>::OnConfigure();
				if (const auto size = DiskSize(root_, GetParams().Text("device")))
					Declare(Kilobytes("disk_kb", *size));
			}

		  private:
			std::string Folder() const {
				const std::string disk = GetParams().Text("device");
				return disk.empty() ? "" : MountPoint(root_, disk);
			}
			const std::string root_;
		};

		// BB sends no MRS messages over these yet.
		class LinkNode : public PartNode<CommunicationDevice>, public LinkState {
		  public:
			explicit LinkNode(std::string root) : root_(std::move(root)) {}
			Reading Read() const override {
				const std::string type = TypeKey().substr(0, TypeKey().find('.')), device = GetParams().Text("device");
				if ((type == "network" || type == "can") && !device.empty())
					return ReadInterface(root_, device);
				Reading found;
				found.note = "found, but BB does not use it yet";
				return found;
			}
			bool Send(const std::string &, const std::string &) override { return false; }
			std::vector<std::string> Receive() override { return {}; }

		  private:
			const std::string root_;
		};
		struct BlockNode : PartNode<ComplexDevice> {
			void Expand(const DeviceRegistry &) override {}
		};

		// The MRS node code for a part type; the class registered for the type has to match it.
		struct PartType {
			const char *name;
			const char *code;
		};
		const PartType kPartTypes[] = {
		    {"display", "D_A"},    {"speaker", "D_A"},                                            // actuators
		    {"microphone", "D_S"}, {"camera", "D_S"},  {"keyboard", "D_S"}, {"mouse", "D_S"},     // sensors
		    {"input", "D_S"},                                                                     // another input device
		    {"serial", "D_C"},     {"can", "D_C"},     {"network", "D_C"},  {"bluetooth", "D_C"}, // communication
		    {"storage", "D_M"},                                                                   // storage
		    {"hub", "D_X"},        {"device", "D_X"},  {"unknown", "D_X"},                        // device: has several functions
		};
		const char *CodeOf(const std::string &type) {
			for (const PartType &t : kPartTypes)
				if (type == t.name)
					return t.code;
			throw std::logic_error("no node type for " + type);
		}

		// ---- The definition

		Record &AddChild(Record &parent, Record child) {
			parent.fields.push_back(Field::MakeRef(parent.children.size()));
			parent.children.push_back(std::move(child));
			return parent.children.back();
		}

		Record Node(const std::string &code, const std::string &name, const std::string &type, const Params &params) {
			Record node;
			node.kind = 'D';
			node.code = code;
			node.fields = {Field::MakeText(FieldType::Id, name), Field::MakeText(FieldType::Id, type)};
			for (Field &field : params.ToFields())
				node.fields.push_back(std::move(field));
			return node;
		}

		// The hub that "1-2.1" is plugged into: "1-2". Empty for a port of the Jetson itself.
		std::string HubAddress(const std::string &address) {
			const std::size_t dot = address.rfind('.');
			return dot == std::string::npos ? std::string() : address.substr(0, dot);
		}

		// The connector a part is plugged into, directly or through hubs. The nearest one counts, because a connector can
		// itself be on a hub that is soldered to the board.
		const BoardPort *FindPort(const std::vector<BoardPort> &ports, const std::string &type, const std::string &address) {
			for (std::string at = address; !at.empty(); at = HubAddress(at))
				for (const BoardPort &port : ports)
					if (port.type == type && std::find(port.addresses.begin(), port.addresses.end(), at) != port.addresses.end())
						return &port;
			return nullptr;
		}

		class Builder {
		  public:
			Builder(const std::vector<BoardPort> &ports, const std::vector<Part> &parts) : ports_(ports), parts_(parts) {}

			// Names are unique in the whole tree, so that a task can use the short name.
			// False when the name was taken.
			bool Reserve(const Record &node) {
				const bool free = names_.insert(node.fields.at(0).s).second;
				for (const Record &child : node.children)
					if (child.kind == 'D')
						Reserve(child);
				return free;
			}

			// The parts on the internal or on the other ports. A part is inside the hub it is plugged into, unless only one of
			// the two is inside BB.
			void Add(Record &parent, bool internal, const std::string &hub = {}) {
				for (std::size_t i = 0, next; i < parts_.size(); i = next) {
					const Part &part = parts_[i];
					for (next = i + 1; next < parts_.size() && SameDevice(parts_[next], part);)
						++next;
					const BoardPort *port = FindPort(ports_, part.port, part.address);
					if (Internal(part.port, part.address) != internal || HubOf(part) != hub)
						continue;
					// A display with sound is a display and a speaker; a USB device with two functions is one block.
					const bool block = part.port == "USB" && next - i > 1;
					Record *into = &parent;
					if (block) {
						Part whole = part;
						whole.type = "device";
						whole.device.clear();
						whole.is_default = false;
						into = &AddPart(parent, whole, port);
					}
					for (std::size_t k = i; k < next; ++k) {
						Part function = parts_[k];
						if (block)
							function.model.clear(); // the block has it
						Record &node = AddPart(*into, function, port);
						if (function.type == "hub")
							Add(node, internal, function.address);
					}
				}
			}

			// The fixed parts that are not connected now.
			void AddMissing(Record &parent) {
				for (const BoardPort &port : ports_) {
					const char *type = port.type == "HDMI" ? "display" : port.type == "CSI" ? "camera" : nullptr;
					if (port.internal && type && std::none_of(parts_.begin(), parts_.end(), [&](const Part &p) {
						    return FindPort(ports_, p.port, p.address) == &port;
					    }))
						AddPart(parent,
						        {type, port.type, port.addresses[0], "", "", "", "", port.type == "HDMI" && !HasDisplay()},
						        &port);
				}
			}

		  private:
			bool HasDisplay() const {
				return std::any_of(parts_.begin(), parts_.end(), [](const Part &p) { return p.type == "display"; });
			}
			static bool SameDevice(const Part &a, const Part &b) { return a.port == b.port && a.address == b.address; }
			bool Internal(const std::string &type, const std::string &address) const {
				const BoardPort *port = FindPort(ports_, type, address);
				return port && port->internal;
			}
			std::string HubOf(const Part &part) const {
				const std::string hub = part.port == "USB" ? HubAddress(part.address) : std::string();
				return hub.empty() || Internal("USB", hub) != Internal("USB", part.address) ? std::string() : hub;
			}

			Record &AddPart(Record &parent, const Part &part, const BoardPort *port) {
				std::string name = part.type;
				for (int n = 2; !names_.insert(name).second; ++n)
					name = part.type + "_" + std::to_string(n);
				Params params;
				params.Add("port", StrValue(part.port));
				params.Add("address", StrValue(part.address));
				if (port)
					params.Add("connector", StrValue(port->name));
				if (!part.model.empty())
					params.Add("model", StrValue(part.model));
				if (!part.device.empty())
					params.Add("device", StrValue(part.device));
				if (!part.size.empty())
					params.Add("size", StrValue(part.size));
				if (part.is_default)
					params.Add("default", BoolValue(true));
				return AddChild(parent, Node(CodeOf(part.type), name, part.type + ".linux", params));
			}

			const std::vector<BoardPort> &ports_;
			const std::vector<Part> &parts_;
			std::set<std::string> names_;
		};

		class PartPorts : public MRS::Port::IPortProvider {
		  public:
			explicit PartPorts(std::shared_ptr<const std::vector<Part>> parts) : parts_(std::move(parts)) {}

			std::vector<MRS::Port::PortInfo> Scan() override {
				std::vector<MRS::Port::PortInfo> ports;
				for (const Part &part : *parts_)
					if (ports.empty() || ports.back().address != part.address) // the functions of one device follow each other
						ports.emplace_back(*PortType::FromName(part.port), part.address, part.id);
				return ports;
			}
			std::unique_ptr<MRS::Port::Port> Open(const MRS::Port::PortAssignment &assignment) override {
				for (const Part &part : *parts_)
					if (part.port == assignment.type.Name() && part.address == assignment.address)
						return std::make_unique<MRS::Port::Port>(assignment);
				return nullptr;
			}
			std::vector<PortType> PortTypes() const override {
				return {*PortType::FromName("USB"), *PortType::FromName("HDMI"), *PortType::FromName("CSI"),
				        *PortType::FromName("NET")};
			}

		  private:
			std::shared_ptr<const std::vector<Part>> parts_;
		};
	} // namespace

	std::vector<BoardPort> ReadPortList(const std::string &text) {
		std::vector<BoardPort> ports;
		std::istringstream lines(text);
		std::string line;
		for (int number = 1; std::getline(lines, line); ++number) {
			std::istringstream words(line.substr(0, line.find('#')));
			BoardPort port;
			std::string status, address;
			if (!(words >> port.name))
				continue;
			words >> port.type >> status;
			while (words >> address)
				port.addresses.push_back(address);
			const bool known_type = port.type == "HDMI" || port.type == "CSI" || port.type == "USB" || port.type == "NET";
			if (!known_type || (status != "internal" && status != "external" && status != "unused") || port.addresses.empty())
				throw std::runtime_error("ports.txt line " + std::to_string(number) +
				                         ": expected NAME, HDMI|CSI|USB|NET, internal|external|unused, ADDRESS...");
			port.internal = status == "internal";
			ports.push_back(std::move(port));
		}
		return ports;
	}

	std::string TreeDefinition(const std::string &base, const std::vector<BoardPort> &ports, const std::vector<Part> &parts,
	                           const std::vector<NetworkSensor> &network) {
		auto parsed = MRS::Protocol::Parse(base);
		if (!parsed.Ok())
			throw std::runtime_error("bb.mrsd: " + parsed.error->message);
		for (Record &head : parsed.document.records) {
			if (head.code != "D_H")
				continue;
			Builder builder(ports, parts);
			builder.Reserve(head);
			std::vector<Record> sensors; // before the scanned parts get their names
			for (const NetworkSensor &sensor : network) {
				Params params;
				params.Add("model", StrValue(sensor.text));
				sensors.push_back(Node("D_S", sensor.name, sensor.type, params));
				if (!builder.Reserve(sensors.back()))
					throw std::runtime_error("the device tree has another '" + sensor.name + "' already");
			}
			for (Record &child : head.children)
				if (child.code == "D_X" && child.fields.at(0).s == kInside) {
					builder.Add(child, true);
					builder.AddMissing(child);
					Record outside = Node("D_J", kOutside, "bus", {});
					builder.Reserve(outside);
					builder.Add(outside, false);
					for (Record &sensor : sensors)
						AddChild(outside, std::move(sensor));
					if (!outside.children.empty()) // MRS has no joint without children
						AddChild(head, std::move(outside));
					return MRS::Protocol::Write(parsed.document);
				}
		}
		throw std::runtime_error(std::string("bb.mrsd: the head node has no D_X named ") + kInside);
	}

	void RegisterPartTypes(DeviceRegistry &registry, const PartContext &context) {
		registry.Add("storage.memory", [root = context.root] { return std::make_unique<MemoryNode>(root); });
		registry.Register<SystemDiskNode>("storage.disk");
		for (const PartType &type : kPartTypes) {
			const std::string key = std::string(type.name) + ".linux", code = type.code;
			if (key == "display.linux")
				registry.Add(key, [context] { return std::make_unique<ScreenNode>(context); });
			else if (key == "speaker.linux")
				registry.Add(key, [context] { return std::make_unique<LinuxSpeakerNode>(context); });
			else if (key == "microphone.linux" || key == "camera.linux")
				continue; // the audio and camera modules have their classes
			else if (code == "D_S")
				registry.Register<InputNode>(key);
			else if (code == "D_C")
				registry.Add(key, [root = context.root] { return std::make_unique<LinkNode>(root); });
			else if (code == "D_M")
				registry.Add(key, [root = context.root] { return std::make_unique<DiskNode>(root); });
			else
				registry.Register<BlockNode>(key);
		}
	}

	std::unique_ptr<MRS::Port::IPortProvider> MakePartPorts(std::shared_ptr<const std::vector<Part>> parts) {
		return std::make_unique<PartPorts>(std::move(parts));
	}
} // namespace bb
