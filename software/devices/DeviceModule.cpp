// The port scan and BB's device tree: tree and scan. Writes Status::devices.
#include <algorithm>
#include <cstdlib>
#include <functional>

#include "../agent/commands/CommandConfig.h"
#include "../agent/face/Faces.h"
#include "Scan.h"
#include "Tree.h"
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		using MRS::Device::DeviceNode;
		using MRS::Device::NodeKind;

		// "J4 HDMI" or "USB 1-2.1"; with a hub in between, "J9 USB 1-1.2".
		std::string PortText(const std::string &connector, const std::string &port, const std::string &address) {
			return (connector.empty() ? "" : connector + " ") + port + (port == "USB" ? " " + address : "");
		}

		std::string Describe(const Part &part) {
			std::string text = part.type + ", " + PortText("", part.port, part.address);
			for (const std::string &more : {part.model, part.size, part.device, std::string(part.is_default ? "default" : "")})
				if (!more.empty())
					text += ", " + more;
			return text;
		}

		class DeviceModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				if (const char *root = std::getenv("BB_SCAN_ROOT"))
					root_ = root;
				ports_ = ReadPortList(agent.ReadFile("ports.txt"));
				PartContext context;
				context.root = root_;
				context.show = [&agent](const std::string &text) { agent.State().message = text; };
				context.faces = [&agent] { return FaceNames(agent); };
				context.sound_files = [&agent] {
					std::vector<std::string> types;
					for (const auto &player : ReadCommandConfig(agent).players)
						types.push_back(player.first);
					return types;
				};
				RegisterPartTypes(agent.Head().Devices(), context);
				agent.Head().Platform().AddProvider(MakePartPorts(parts_));
				agent.Commands().Add({"tree", "", "shows the device tree: what is connected to BB",
				                      [&agent](const Call &c) { return Tree(agent, c); }, true});
				agent.Commands().Add({"scan", "", "looks for connected devices and updates the device tree",
				                      [this, &agent](const Call &c) { return Scan(agent, c); }});
			}

			void Start(Agent &agent) override { Rebuild(agent, ScanPorts(root_)); }

			void OnHeadRebuilt(Agent &agent) override {
				std::vector<DeviceStatus> &devices = agent.State().devices;
				devices.clear();
				const std::function<void(DeviceNode &, int, bool, bool)> add = [&](DeviceNode &node, int depth, bool inside,
				                                                                   bool outside) {
					if (inside)
						node.SetVirtual(true); // a fixed part of BB, not something that is connected to it
					outside |= node.Kind() == NodeKind::Joint && node.LocalName() == kOutside;
					devices.push_back(StatusOf(node, depth, outside));
					inside |= node.Kind() == NodeKind::Complex && node.LocalName() == kInside;
					for (const auto &child : node.Children())
						add(*child, depth + 1, inside, outside);
				};
				add(agent.Head().Robot().tree.Head(), 0, false, false);
			}

			void Tick(Agent &agent, double) override {
				if (waiting_ && Free(agent))
					Rebuild(agent, ScanPorts(root_)); // again, because the task may have taken long
			}

		  private:
			// Between two tasks of a set the controller is idle too, but the task module still has to read the result.
			static bool Free(Agent &agent) { return !agent.Head().Busy() && agent.State().task.state == TaskState::STOPPED; }

			void Rebuild(Agent &agent, std::vector<Part> parts) {
				waiting_ = false;
				const std::string definition =
				    TreeDefinition(agent.ReadFile("bb.mrsd"), ports_, parts, agent.Head().NetworkSensors());
				std::swap(*parts_, parts);
				try {
					agent.Head().Rebuild(definition);
				} catch (...) {
					std::swap(*parts_, parts); // the head node kept the old tree
					throw;
				}
			}

			Outcome Scan(Agent &agent, const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: scan");
				std::vector<Part> found = ScanPorts(root_);
				const std::vector<Part> &known = *parts_;
				int changes = 0;
				const auto print_missing = [&](const std::vector<Part> &from, const std::vector<Part> &in, const char *sign) {
					for (const Part &part : from)
						if (std::find(in.begin(), in.end(), part) == in.end()) {
							call.print(sign + Describe(part));
							++changes;
						}
				};
				print_missing(known, found, "- ");
				print_missing(found, known, "+ ");
				waiting_ = false;
				if (!changes)
					return Result::Ok("no changes");
				const std::string text = std::to_string(changes) + (changes == 1 ? " change" : " changes");
				if (!Free(agent)) {
					waiting_ = true;
					return Result::Ok(text + "; the tree is updated when no task is active");
				}
				Rebuild(agent, std::move(found));
				return Result::Ok(text);
			}

			static Outcome Tree(Agent &agent, const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: tree");
				const auto name = [](const DeviceStatus &d) {
					return std::string(static_cast<std::size_t>(d.depth) * 2, ' ') + d.name;
				};
				std::size_t width = 0;
				for (const DeviceStatus &d : agent.State().devices)
					width = std::max(width, name(d).size());
				for (const DeviceStatus &d : agent.State().devices) {
					std::string line = name(d);
					if (d.is_virtual || !d.detail.empty()) {
						line.resize(width + 2, ' ');
						line += d.detail;
						if (d.is_virtual)
							line += d.detail.empty() ? "(virtual)" : " (virtual)";
					}
					call.print(line);
				}
				return Result::Ok();
			}

			static DeviceStatus StatusOf(const DeviceNode &node, int depth, bool external) {
				DeviceStatus status;
				status.depth = depth;
				status.name = node.LocalName();
				status.type = node.TypeKey().substr(0, node.TypeKey().find('.'));
				status.external = external;
				status.is_virtual = node.IsVirtual();
				status.available = node.Available();
				const auto &params = node.GetParams();
				if (const std::string port = params.Text("port"); !port.empty())
					status.detail = PortText(params.Text("connector"), port, params.Text("address"));
				for (const char *key : {"model", "size", "device"})
					if (const std::string text = params.Text(key); !text.empty())
						status.detail += (status.detail.empty() ? "" : ", ") + text;
				if (params.Bool("default", false) && node.Available())
					status.detail += ", default";
				if (!node.Available())
					// The nodes made from a scan have one port, and only lack it when nothing is connected there.
					status.detail += params.Has("address") ? ": nothing connected" : node.FaultReason();
				return status;
			}

			std::string root_;
			std::vector<BoardPort> ports_;
			// What is in the tree. Shared with the platform, which outlives this module.
			std::shared_ptr<std::vector<Part>> parts_ = std::make_shared<std::vector<Part>>();
			bool waiting_ = false; // a scan found changes while a task was active
		};
	} // namespace

	std::unique_ptr<Module> MakeDeviceModule() {
		return std::make_unique<DeviceModule>();
	}
} // namespace bb
