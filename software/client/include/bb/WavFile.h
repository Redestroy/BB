#pragma once
// Sound as a wav file, for the programs and services that BB gives it to.
#include <cstdint>
#include <string>
#include <vector>

namespace bb {
	// One channel of 16-bit samples, `rate` a second.
	std::string WavFile(int rate, const std::vector<std::int16_t> &sound);
} // namespace bb
