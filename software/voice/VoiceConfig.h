#pragma once
// voice.conf, and voice.local.conf over it. config/README.md has the format.
#include "../agent/llm/Helper.h"

namespace bb {
	struct VoiceConfig {
		Backends services;   // `price.in` is dollars for an hour of sound
		Route use;           // the services, in the order they are tried
		double wait = 8;     // s until someone speaks
		double longest = 15; // s of speech
		double before = 0.5; // s of sound before the speech, so that the first word is whole
		bool loud = false;   // speech is a cue by itself
	};

	// Without the files, everything has its default and there is no service. Throws std::runtime_error, with the file and
	// line of a mistake.
	VoiceConfig ReadVoiceConfig(const Agent &agent);
} // namespace bb
