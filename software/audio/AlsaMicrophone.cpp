#include "AlsaMicrophone.h"

#include <cmath>
#include <cstring>
#include <stdexcept>

#include <mrs/BuildError.h>

namespace bb {
	namespace {
		constexpr double kRetry = 2;  // s until a microphone that failed is tried again
		constexpr double kSilent = 3; // s without any sound, not even noise, that are a failure
		constexpr double kJump = 0.3; // s that the clocks may be apart
	} // namespace

	void AlsaMicrophoneNode::OnConfigure() {
		MicrophoneNode::OnConfigure();
		const auto type = MRS::Port::PortType::FromName(GetParams().Text("port"));
		if (!type)
			throw MRS::BuildError("needs a parameter `port`");
		DeclarePort("port", *type, GetParams().Text("address"), false);
	}

	// Its control is called Mic on USB microphones. Without one, the sound comes all the same, so a failure does not matter.
	void AlsaMicrophoneNode::SetVolume() {
		const std::string device = GetParams().Text("device"); // hw:2,0
		const std::size_t colon = device.find(':') + 1;
		mixer_ = StartProcess({{"amixer", "-q", "-c", device.substr(colon, device.find(',') - colon), "sset", "Mic",
		                        std::to_string(volume_) + "%", "cap"},
		                       "",
		                       5});
	}

	void AlsaMicrophoneNode::Sample(double t, std::vector<MRS::Environment::View> &out) {
		if (!open_)
			return;
		if (mixer_ && mixer_->Poll([](const std::string &) {}))
			mixer_.reset();
		if (!recorder_) {
			if (t < retry_)
				return;
			retry_ = t + kRetry;
			heard_ = t;
			next_.reset();
			rest_.clear();
			try {
				if (volume_ >= 0) // also after it was plugged in again
					SetVolume();
				// `plug` converts, for a microphone that has only other rates or two channels.
				recorder_ = std::make_unique<ProcessStream>(ProcessSpec{
				    {"env", "LC_ALL=C", "arecord", "-q", "-D", "plug" + GetParams().Text("device"), "-t", "raw", "-f", "S16_LE",
				     "-c", "1", "-r", std::to_string(rate_), "--buffer-time=500000", "--period-time=50000"}});
			} catch (const std::exception &e) {
				problem_ = e.what();
			}
			return;
		}

		std::string data = std::move(rest_);
		rest_.clear();
		const bool runs = recorder_->Read(data);
		Sound sound;
		sound.rate = rate_;
		sound.samples.resize(data.size() / 2);
		std::memcpy(sound.samples.data(), data.data(), sound.samples.size() * 2);
		rest_ = data.substr(sound.samples.size() * 2);
		if (!sound.samples.empty()) {
			problem_.clear();
			heard_ = t;
			// The samples count the time, because they come in uneven portions. The two clocks drift apart slowly.
			const double seconds = static_cast<double>(sound.samples.size()) / rate_, start = t - seconds;
			sound.start = next_ && std::abs(*next_ - start) < kJump ? *next_ + 0.01 * (start - *next_) : start;
			next_ = sound.End();
			if (!playback_->Playing())
				out.push_back(ToView(sound, LocalName()));
		}
		if (!runs || t - heard_ > kSilent) {
			problem_ = recorder_->Error();
			if (problem_.empty())
				problem_ = "it gives no sound";
			recorder_.reset();
			retry_ = t + kRetry;
		}
	}
} // namespace bb
