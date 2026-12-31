#pragma once
// A microphone that hears a file, so that everything behind the microphone can be tried without one.
#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>

#include "Wav.h"
#include "bb/Audio.h"

namespace bb {
	// What the virtual microphone hears. It outlives the node, which is new after each rebuild of the tree.
	class Playback {
	  public:
		void Start(std::unique_ptr<WavReader> file) {
			file_ = std::move(file);
			start_.reset();
			played_ = 0;
		}
		void Stop() { file_.reset(); }
		bool Playing() const { return file_ != nullptr; }
		// When the first sample was heard; empty before that.
		std::optional<double> StartTime() const { return start_; }

		// The sound up to time t, at normal speed. Empty when there is none.
		Sound Next(double t) {
			Sound sound;
			if (!file_)
				return sound;
			if (!start_)
				start_ = t;
			sound.rate = file_->Rate();
			sound.start = *start_ + static_cast<double>(played_) / sound.rate;
			const auto due = static_cast<std::size_t>(std::max(0.0, t - *start_) * sound.rate);
			if (due <= played_)
				return sound;
			const std::size_t count = due - played_;
			sound.samples = file_->Read(count);
			played_ += sound.samples.size();
			if (sound.samples.size() < count)
				Stop();
			return sound;
		}

	  private:
		std::unique_ptr<WavReader> file_;
		std::optional<double> start_;
		std::size_t played_ = 0;
	};

	class VirtualMicrophoneNode : public MicrophoneNode {
	  public:
		explicit VirtualMicrophoneNode(std::shared_ptr<Playback> playback) : playback_(std::move(playback)) {}
		void Sample(double t, std::vector<MRS::Environment::View> &out) override {
			if (const Sound sound = playback_->Next(t); !sound.samples.empty())
				out.push_back(ToView(sound, LocalName()));
		}
		std::string Unused() const override { return playback_->Playing() ? "" : "hears the files of 'hear'"; }

	  private:
		std::shared_ptr<Playback> playback_;
	};
} // namespace bb
