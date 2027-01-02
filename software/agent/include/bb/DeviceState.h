#pragma once
// What a device node can say about itself beyond its MRS capabilities, for the commands `actuators`, `storage` and
// `communication`. A node without this is shown with its capabilities alone. SensorState.h is the same for sensors.
//
// A page that is open asks twice a second, so nothing here may take long.
#include <optional>
#include <string>
#include <vector>

namespace bb {
	struct ActuatorAction {
		std::string name;  // the code of an MRS action, or a BB command with what it takes, such as "play FILE"
		std::string range; // what it can take, such as "mp3, wav"
	};

	class ActuatorState {
	  public:
		virtual ~ActuatorState() = default;
		// What BB can do with it. An MRS action of the node that is not here is shown with its limits.
		virtual std::vector<ActuatorAction> Actions() const = 0;
		// What turns an action into signals for the device, such as a driver. Empty for the robot controller of MRS.
		virtual std::string Controller() const { return {}; }
		// What it does right now, or empty.
		virtual std::string Busy() const { return {}; }
	};

	class StorageState {
	  public:
		struct Amount {
			double size = 0, left = 0; // bytes
		};
		virtual ~StorageState() = default;
		// Nothing when it cannot be told, which Note explains.
		virtual std::optional<Amount> Read() const = 0;
		virtual std::string Note() const { return {}; }
	};

	class LinkState {
	  public:
		struct Reading {
			bool up = false;                      // it can carry data now
			std::string note;                     // why it cannot, or what is missing
			std::optional<double> speed;          // Mbit/s
			std::optional<double> received, sent; // bytes since it was started
			std::vector<std::string> addresses;
		};
		virtual ~LinkState() = default;
		virtual Reading Read() const = 0;
	};
} // namespace bb
