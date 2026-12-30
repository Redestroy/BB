#include "Processors.h"

#include <algorithm>
#include <cmath>

namespace bb {
	namespace {
		constexpr double kFrame = 0.02;          // s
		constexpr int kStartFrames = 4;          // a click or a knock is shorter
		constexpr std::size_t kRoomFrames = 250; // 5 s: long enough to hold a pause between words
		constexpr std::size_t kFirstFrames = 50; // before that, the room is taken to be quiet
		constexpr double kQuietRoom = -60.0;     // dB
		constexpr double kLoudestRoom = -30.0;   // dB; above it, speech could not be told apart
		constexpr double kFresh = 1.0;           // s

		double Level(const std::int16_t *samples, std::size_t count) {
			double sum = 0;
			for (std::size_t i = 0; i < count; ++i)
				sum += static_cast<double>(samples[i]) * samples[i];
			return std::max(-90.0, 10 * std::log10(sum / static_cast<double>(count) / (32768.0 * 32768.0) + 1e-12));
		}
	} // namespace

	void SpeechProcessor::Process(const MRS::Environment::View &view, MRS::Environment::Worldview &world, double) {
		Sound sound = SoundOf(view);
		if (sound.samples.empty())
			return;
		if (heard_until_ < 0) {
			world.SetMaxAge("audio.level", kFresh);
			world.SetMaxAge("audio.speech", kFresh + settings_.silence);
		}
		if (!rest_.samples.empty() && rest_.rate == sound.rate && std::abs(sound.start - rest_.End()) < kFrame) {
			rest_.samples.insert(rest_.samples.end(), sound.samples.begin(), sound.samples.end());
			sound = std::move(rest_);
		}
		const auto size = std::max<std::size_t>(1, static_cast<std::size_t>(sound.rate * kFrame));
		double loudest = -90.0;
		std::size_t at = 0;
		for (; at + size <= sound.samples.size(); at += size) {
			const double level = Level(&sound.samples[at], size), start = sound.start + static_cast<double>(at) / sound.rate;
			loudest = std::max(loudest, level);
			Frame(level, start, start + kFrame, world);
		}
		heard_until_ = sound.End();
		if (at > 0) {
			world.SetScalar("audio.level", loudest, heard_until_, Name());
			world.SetBool("audio.speech", speech_, heard_until_, Name());
		}
		rest_ = {sound.start + static_cast<double>(at) / sound.rate,
		         sound.rate,
		         {sound.samples.begin() + static_cast<std::ptrdiff_t>(at), sound.samples.end()}};
	}

	void SpeechProcessor::Frame(double level, double start, double end, MRS::Environment::Worldview &world) {
		// The room is what the quietest tenth of the last seconds was like. Speech has pauses, a fan has none.
		double room = kQuietRoom;
		if (levels_.size() >= kFirstFrames) {
			std::vector<double> sorted(levels_.begin(), levels_.end());
			const auto tenth = sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 10);
			std::nth_element(sorted.begin(), tenth, sorted.end());
			room = std::min(*tenth, kLoudestRoom);
		}
		levels_.push_back(level);
		if (levels_.size() > kRoomFrames)
			levels_.pop_front();

		const double needed = std::max(room + settings_.above, settings_.quietest);
		if (level >= needed) {
			if (loud_++ == 0 && !speech_)
				loud_since_ = start;
		} else
			loud_ = 0;
		if (!speech_ && loud_ >= kStartFrames) {
			speech_ = true;
			world.SetScalar("audio.speech_start", loud_since_, end, Name());
		}
		if (!speech_)
			return;
		if (level >= needed - 3) // words fade out
			loud_until_ = end;
		else if (end - loud_until_ >= settings_.silence)
			EndSpeech(world, end);
	}

	void SpeechProcessor::EndSpeech(MRS::Environment::Worldview &world, double t) {
		speech_ = false;
		loud_ = 0;
		world.SetScalar("audio.speech_end", loud_until_, t, Name());
	}

	// Without sound no view comes. Nobody speaks then, which is not the same as not knowing: a condition can wait for it.
	void SpeechProcessor::Tick(MRS::Environment::Worldview &world, double t) {
		if (t - heard_until_ < settings_.silence)
			return;
		if (speech_)
			EndSpeech(world, t);
		world.SetBool("audio.speech", false, t, Name());
	}
} // namespace bb
