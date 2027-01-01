#pragma once
// A microphone that Linux knows, such as one on USB. The program arecord brings its sound, as aplay does for `play`.
#include <memory>
#include <optional>
#include <string>

#include "VirtualMicrophone.h"
#include "bb/Process.h"

namespace bb {
	class AlsaMicrophoneNode : public MicrophoneNode {
	  public:
		// `volume` in percent, or less than 0 to leave it as it is.
		AlsaMicrophoneNode(int rate, int volume, std::shared_ptr<const Playback> playback)
		    : rate_(rate), volume_(volume), playback_(std::move(playback)) {}

		// BB listens to one microphone. The others stay closed, so that other programs can use them.
		void Open() { open_ = true; }
		bool IsOpen() const { return open_; }
		bool IsDefault() const { return GetParams().Bool("default", false); }
		// Why there is no sound, or empty.
		std::string Problem() const override { return problem_; }
		std::string Unused() const override {
			return !open_ ? "not used" : playback_->Playing() ? "waits until 'hear' ends" : "";
		}

		void Sample(double t, std::vector<MRS::Environment::View> &out) override;

	  protected:
		void OnConfigure() override;

	  private:
		void SetVolume();

		const int rate_, volume_;
		// While the virtual microphone hears a file, this one is deaf: two at once would mix in the store.
		const std::shared_ptr<const Playback> playback_;
		bool open_ = false;
		std::unique_ptr<ProcessStream> recorder_;
		std::unique_ptr<Job> mixer_;
		std::string problem_, rest_;   // rest: half a sample
		double retry_ = 0, heard_ = 0; // s
		std::optional<double> next_;   // the time of the next sample
	};
} // namespace bb
