#pragma once
// The view processors for sound (MRS spec 05). Another algorithm for the raw sound is one more of these: it subscribes to
// V_AUD, and AudioModule::Setup adds it with HeadNode::AddProcessor.
#include <deque>
#include <memory>

#include "bb/Audio.h"

namespace bb {
	// Keeps the sound for whoever asks later.
	class StoreProcessor : public MRS::Environment::IViewProcessor {
	  public:
		static constexpr const char *kName = "AudioStore";

		explicit StoreProcessor(std::shared_ptr<AudioStore> store) : store_(std::move(store)) {}
		std::string Name() const override { return kName; }
		std::vector<std::string> Subscriptions() const override { return {kAudioView}; }
		void Process(const MRS::Environment::View &view, MRS::Environment::Worldview &, double) override {
			store_->Add(SoundOf(view));
		}
		const AudioStore &Store() const { return *store_; }

	  private:
		std::shared_ptr<AudioStore> store_;
	};

	struct SpeechSettings {
		double above = 12.0;     // dB louder than the room
		double quietest = -50.0; // dB; anything below is never speech
		double silence = 0.8;    // s without speech that end it
	};

	// Tells speech from the noise of the room by its loudness. 0 dB is the loudest there can be.
	//
	//   audio.level         dB, of the loudest 20 ms in the last view
	//   audio.speech        whether someone speaks; no when there is no sound at all. Goes on through pauses shorter than
	//   `silence` audio.speech_start  when that began, s audio.speech_end    when the last one ended, s; written when `silence`
	//   has passed
	class SpeechProcessor : public MRS::Environment::IViewProcessor {
	  public:
		explicit SpeechProcessor(SpeechSettings settings) : settings_(settings) {}
		std::string Name() const override { return "Speech"; }
		std::vector<std::string> Subscriptions() const override { return {kAudioView}; }
		std::vector<std::string> Provides() const override {
			return {"audio.level", "audio.speech", "audio.speech_start", "audio.speech_end"};
		}
		void Process(const MRS::Environment::View &view, MRS::Environment::Worldview &world, double t) override;
		void Tick(MRS::Environment::Worldview &world, double t) override;

	  private:
		void Frame(double level, double start, double end, MRS::Environment::Worldview &world);
		void EndSpeech(MRS::Environment::Worldview &world, double t);

		SpeechSettings settings_;
		Sound rest_;                // less than a frame, until more comes
		double heard_until_ = -1e9; // s; the end of the last view
		std::deque<double> levels_; // of the last frames
		int loud_ = 0;              // frames in a row
		double loud_since_ = 0.0, loud_until_ = 0.0;
		bool speech_ = false;
	};
} // namespace bb
