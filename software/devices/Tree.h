#pragma once
// From a port scan to an MRS device tree: the port list, the node types and the definition.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <mrs/device/DeviceRegistry.h>
#include <mrs/port/Port.h>

#include "Scan.h"
#include "bb/HeadNode.h"

namespace bb {
	// One line of config/ports.txt, which explains the fields.
	struct BoardPort {
		std::string name;
		std::string type;
		bool internal = false;
		std::vector<std::string> addresses;
	};
	// Throws std::runtime_error for a line it cannot read.
	std::vector<BoardPort> ReadPortList(const std::string &text);

	// The head node's children: BB's own parts are inside kInside, everything else is on the joint kOutside,
	// which is only there when it has something.
	inline constexpr const char *kInside = "jetson";
	inline constexpr const char *kOutside = "external";

	// `base` (config/bb.mrsd) with a node for every part. Parts on internal ports, and the display or camera that belongs
	// on an internal HDMI or CSI port, go inside; the rest go outside, and so do the sensors on the network. Throws when
	// `base` is not usable.
	std::string TreeDefinition(const std::string &base, const std::vector<BoardPort> &ports, const std::vector<Part> &parts,
	                           const std::vector<NetworkSensor> &network = {});

	// Adds the node types, one for each Part::type: "keyboard" is `keyboard.linux`. A node is available when something is
	// connected to its port. They have no MRS capabilities yet: a driver for one adds what it can do.
	// Displays and speakers are the classes of bb/Devices.h.
	struct PartContext {
		std::function<void(const std::string &)> show;         // puts a text on the screen that BB itself runs on
		std::function<std::vector<std::string>()> faces;       // that this screen can show
		std::function<std::vector<std::string>()> sound_files; // the types that BB can play
		std::string root;                                      // as for ScanPorts
	};
	// Adds `storage.disk` and `storage.memory` of bb.mrsd too.
	void RegisterPartTypes(MRS::Device::DeviceRegistry &registry, const PartContext &context);

	// Offers MRS the ports in `parts`, which the owner may change between two builds of the tree.
	std::unique_ptr<MRS::Port::IPortProvider> MakePartPorts(std::shared_ptr<const std::vector<Part>> parts);
} // namespace bb
