#pragma once
// Reads a wav file piece by piece, as one channel of 16-bit samples.
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace bb {
	class WavReader {
	  public:
		// Throws std::runtime_error, with the reason, for a file it cannot read.
		explicit WavReader(const std::string &path);

		int Rate() const { return rate_; }
		double Seconds() const { return static_cast<double>(frames_) / rate_; }
		// The next samples, fewer at the end of the file.
		std::vector<std::int16_t> Read(std::size_t count);

	  private:
		std::ifstream file_;
		int rate_ = 0;
		unsigned channels_ = 0, bytes_ = 0; // bytes: of one sample of one channel
		bool is_float_ = false;
		std::uint64_t frames_ = 0, left_ = 0;
	};
} // namespace bb
