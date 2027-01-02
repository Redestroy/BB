#pragma once
// The port scan: what Linux says is connected to the Jetson. Only reads files under /sys and /proc.
#include <string>
#include <vector>

namespace bb {
	// One function of a connected device. A device with several, such as a camera with a microphone, gives one part for
	// each, with the same port and address.
	struct Part {
		std::string type;        // a node type of Tree.cpp, for example "keyboard"; "unknown" when it is not recognised
		std::string port;        // USB, HDMI, CSI or NET
		std::string address;     // the port's name in Linux: "1-2.1" is port 1 of the hub on port 2 of USB bus 1;
		                         // of NET, the network interface, for example "eth0"
		std::string model;       // for people to read; may be empty
		std::string id;          // USB vendor:product, or empty. Serial numbers are never read
		std::string device;      // the name of its driver's device, for example "ttyUSB0", "sda" or "hw:1,0", or empty
		std::string size;        // of a display: "1920x1080", or empty
		bool is_default = false; // the speaker or microphone the system uses unless told otherwise; the first display

		bool operator==(const Part &o) const {
			return type == o.type && port == o.port && address == o.address && model == o.model && id == o.id &&
			       device == o.device && size == o.size && is_default == o.is_default;
		}
	};

	// Everything that is connected, ordered by port, a hub before what is on it. `root` is put before /sys and /proc, so
	// that a test can use a folder with made-up ports.
	std::vector<Part> ScanPorts(const std::string &root = "");
} // namespace bb
