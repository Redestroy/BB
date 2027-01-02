#pragma once
// The device nodes that commands use, whatever hardware is behind them. The device module puts them in the MRS tree.
//
//   FindDevice<DisplayNode>(agent.Head()).ShowText("hello");
//
// A new kind of display or speaker is a class derived from one of these, registered in Tree.cpp.
#include <stdexcept>
#include <string>
#include <type_traits>

#include "bb/DeviceState.h"
#include "bb/HeadNode.h"

namespace bb {
	class SpeakerNode : public MRS::Device::Actuator, public ActuatorState {
	  public:
		// What an ALSA program such as aplay calls it. IsDefault() is true for the speaker the system uses by default;
		// that one goes through the system's own settings, so that several programs can share it.
		std::string AlsaDevice() const { return IsDefault() ? "default" : "plug" + GetParams().Text("device"); }

		// No MRS actions yet: MRS has no action code for sound.
		MRS::Device::ActionStatus Apply(const MRS::Device::Action &, double) override {
			return MRS::Device::ActionStatus::REJECTED;
		}
	};

	class DisplayNode : public MRS::Device::Actuator, public ActuatorState {
	  public:
		// Replaces the text on the display. It may have several lines; an empty text clears it.
		virtual void ShowText(const std::string &text) = 0;

		// No MRS actions yet: MRS has no action code for text.
		MRS::Device::ActionStatus Apply(const MRS::Device::Action &, double) override {
			return MRS::Device::ActionStatus::REJECTED;
		}
	};

	// A display of characters only, such as a 16x2 LCD.
	class CharacterDisplayNode : public DisplayNode {
	  public:
		virtual int Columns() const = 0;
		virtual int Rows() const = 0;
	};

	// A display that can show pictures. The size is 0 when it is not known.
	class PixelDisplayNode : public DisplayNode {
	  public:
		virtual int Width() const = 0;
		virtual int Height() const = 0;
	};

	// The available node of class T with this name, or the default one when `name` is empty. Throws std::runtime_error
	// with a message for the user when there is none, or when nothing is connected to its port. A rebuild of the tree ends the
	// node, so do not keep it.
	template <class T> T &FindDevice(HeadNode &head, const std::string &name = {}) {
		const std::string what = std::is_base_of<DisplayNode, T>::value ? "display" : "speaker";
		std::string others;
		for (MRS::Device::DeviceNode *node : head.Robot().tree.Nodes()) {
			auto *found = dynamic_cast<T *>(node);
			if (!found)
				continue;
			const bool wanted = name.empty() ? found->IsDefault() : found->LocalName() == name;
			if (wanted && found->Available())
				return *found;
			if (wanted)
				throw std::runtime_error(what + " '" + found->LocalName() + "' is not connected");
			if (found->Available())
				others += (others.empty() ? "" : ", ") + found->LocalName();
		}
		std::string problem = "no " + what + " found";
		if (!name.empty())
			problem = "no " + what + " '" + name + "'";
		else if (!others.empty())
			problem = "no default " + what;
		throw std::runtime_error(problem + (others.empty() ? "" : "; there is " + others));
	}
} // namespace bb
