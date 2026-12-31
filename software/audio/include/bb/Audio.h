#pragma once
// Sound in BB, the MRS way: a microphone is a sensor whose sound arrives as views, view processors read them, and what they
// find out goes into world fields. README.md in this folder has the whole picture.
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "bb/HeadNode.h"
#include "bb/SensorState.h"

namespace bb {
	// The code of a view with sound. Its values are the samples a second, then the samples from -32768 to 32767, of one
	// channel. Its stamp is the time of the first sample, its source the name of the microphone.
	inline constexpr const char *kAudioView = "V_AUD";

	// A stretch of sound without gaps.
	struct Sound {
		double start = 0.0; // s, on the controller's clock
		int rate = 0;       // samples a second
		std::vector<std::int16_t> samples;

		double End() const { return rate > 0 ? start + static_cast<double>(samples.size()) / rate : start; }
	};

	MRS::Environment::View ToView(const Sound &sound, const std::string &microphone = {});
	// Throws std::runtime_error for a view that holds no sound.
	Sound SoundOf(const MRS::Environment::View &view);

	// Every microphone, whatever is behind it: Sample adds a V_AUD view with the sound since the last call.
	class MicrophoneNode : public MRS::Device::Sensor, public SensorState {
	  protected:
		void OnConfigure() override { Declare(MRS::Device::Capability::ViewOf(kAudioView)); }
	};

	// The last seconds of sound. MRS world fields hold single values, so the sound itself is kept here, beside them.
	class AudioStore {
	  public:
		explicit AudioStore(double seconds) : seconds_(seconds) {}

		// Short gaps become silence. After a long one, or at another sample rate, the store starts again.
		void Add(const Sound &sound);
		// What there is between two times.
		Sound Between(double from, double to) const;

		double Start() const { return start_; }
		double End() const { return rate_ > 0 ? start_ + static_cast<double>(samples_.size()) / rate_ : start_; }

	  private:
		double seconds_;
		double start_ = 0.0;
		int rate_ = 0;
		std::deque<std::int16_t> samples_;
	};

	// The store that the robot's microphone fills. Throws std::runtime_error when the tree has no microphone that works.
	// A rebuild of the tree keeps the sound, but do not keep the reference.
	const AudioStore &RecentAudio(HeadNode &head);
} // namespace bb
