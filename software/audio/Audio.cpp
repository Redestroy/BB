#include "bb/Audio.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "Processors.h"

namespace bb {
	namespace {
		constexpr double kShortGap = 1.0; // s
	}

	MRS::Environment::View ToView(const Sound &sound, const std::string &microphone) {
		MRS::Environment::View view;
		view.code = kAudioView;
		view.stamp = sound.start;
		view.source = microphone;
		view.values.reserve(sound.samples.size() + 1);
		view.values.push_back(sound.rate);
		view.values.insert(view.values.end(), sound.samples.begin(), sound.samples.end());
		return view;
	}

	Sound SoundOf(const MRS::Environment::View &view) {
		if (view.code != kAudioView || view.values.empty() || !(view.values[0] >= 1 && view.values[0] <= 1e6))
			throw std::runtime_error("not a view with sound");
		Sound sound;
		sound.start = view.stamp;
		sound.rate = static_cast<int>(view.values[0]);
		sound.samples.reserve(view.values.size() - 1);
		for (auto value = view.values.begin() + 1; value != view.values.end(); ++value)
			sound.samples.push_back(static_cast<std::int16_t>(std::clamp(*value, -32768.0, 32767.0)));
		return sound;
	}

	void AudioStore::Add(const Sound &sound) {
		if (sound.rate <= 0 || sound.samples.empty())
			return;
		std::size_t skip = 0;
		const double gap = sound.start - End();
		if (samples_.empty() || sound.rate != rate_ || std::abs(gap) > kShortGap) {
			samples_.clear();
			start_ = sound.start;
			rate_ = sound.rate;
		} else {
			// The clocks of a microphone and of the agent never agree exactly, so a small difference is no gap.
			const long missing = std::lround(gap * rate_), small = rate_ / 20;
			if (missing > small)
				samples_.insert(samples_.end(), static_cast<std::size_t>(missing), 0);
			else if (missing < -small)
				skip = std::min(sound.samples.size(), static_cast<std::size_t>(-missing));
		}
		samples_.insert(samples_.end(), sound.samples.begin() + static_cast<std::ptrdiff_t>(skip), sound.samples.end());
		const auto most = static_cast<std::size_t>(seconds_ * rate_);
		if (samples_.size() > most) {
			const std::size_t old = samples_.size() - most;
			samples_.erase(samples_.begin(), samples_.begin() + static_cast<std::ptrdiff_t>(old));
			start_ += static_cast<double>(old) / rate_;
		}
	}

	Sound AudioStore::Between(double from, double to) const {
		Sound sound;
		sound.rate = rate_;
		sound.start = std::max(from, start_);
		if (rate_ <= 0)
			return sound;
		const auto at = [this](double t) {
			const double sample = std::round((t - start_) * rate_);
			return static_cast<std::ptrdiff_t>(std::clamp(sample, 0.0, static_cast<double>(samples_.size())));
		};
		const std::ptrdiff_t first = at(from), last = std::max(first, at(to));
		sound.start = start_ + static_cast<double>(first) / rate_;
		sound.samples.assign(samples_.begin() + first, samples_.begin() + last);
		return sound;
	}

	const AudioStore &RecentAudio(HeadNode &head) {
		if (const auto *found = dynamic_cast<const StoreProcessor *>(head.Processor(StoreProcessor::kName)))
			return found->Store();
		throw std::runtime_error("no microphone that works");
	}
} // namespace bb
