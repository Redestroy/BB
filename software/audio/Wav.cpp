#include "Wav.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace bb {
	namespace {
		std::uint32_t Number(const char *bytes, int count) { // little endian
			std::uint32_t number = 0;
			for (int i = count; i-- > 0;)
				number = number << 8 | static_cast<unsigned char>(bytes[i]);
			return number;
		}
	} // namespace

	WavReader::WavReader(const std::string &path) : file_(path, std::ios::binary) {
		const std::string name = path.substr(path.rfind('/') + 1);
		const auto fail = [&name](const std::string &why) { throw std::runtime_error("cannot read " + name + ": " + why); };
		file_.seekg(0, std::ios::end);
		const std::streamoff size = file_.tellg();
		file_.seekg(0);
		if (!file_ || size < 0)
			fail("no such file");
		char head[12];
		if (!file_.read(head, 12) || std::memcmp(head, "RIFF", 4) != 0 || std::memcmp(head + 8, "WAVE", 4) != 0)
			fail("not a wav file");

		for (char chunk[8]; file_.read(chunk, 8);) {
			const std::uint32_t length = Number(chunk + 4, 4);
			const std::streamoff start = file_.tellg();
			if (std::memcmp(chunk, "fmt ", 4) == 0) {
				char format[26] = {};
				if (length < 16 || !file_.read(format, std::min<std::uint32_t>(length, sizeof format)))
					fail("its format is cut off");
				std::uint32_t kind = Number(format, 2);
				if (kind == 0xFFFE && length >= 26)
					kind = Number(format + 24, 2); // the "extensible" form has it further on
				channels_ = Number(format + 2, 2);
				const std::uint32_t rate = Number(format + 4, 4), bits = Number(format + 14, 2);
				is_float_ = kind == 3;
				if (!(kind == 1 && (bits == 16 || bits == 24 || bits == 32)) && !(kind == 3 && bits == 32))
					fail("only uncompressed sound with 16, 24 or 32 bits works");
				if (channels_ < 1 || channels_ > 8 || rate < 8000 || rate > 96000)
					fail("only 1 to 8 channels with 8000 to 96000 samples a second work");
				rate_ = static_cast<int>(rate);
				bytes_ = bits / 8;
			} else if (std::memcmp(chunk, "data", 4) == 0) {
				if (rate_ == 0)
					fail("its format is missing");
				// A recorder that was cut off leaves a length of 0 or one that is too long.
				const auto rest = static_cast<std::uint64_t>(size - start);
				frames_ = left_ = (length == 0 ? rest : std::min<std::uint64_t>(length, rest)) / (channels_ * bytes_);
				if (frames_ == 0)
					break;
				return;
			}
			file_.seekg(start + static_cast<std::streamoff>(length) + (length & 1));
		}
		fail("no sound in it");
	}

	std::vector<std::int16_t> WavReader::Read(std::size_t count) {
		count = static_cast<std::size_t>(std::min<std::uint64_t>(count, left_));
		const std::size_t frame = channels_ * bytes_;
		std::vector<char> raw(count * frame);
		file_.read(raw.data(), static_cast<std::streamsize>(raw.size()));
		count = static_cast<std::size_t>(file_.gcount()) / frame;
		left_ = count == raw.size() / frame ? left_ - count : 0;

		std::vector<std::int16_t> samples(count);
		for (std::size_t i = 0; i < count; ++i) {
			double sum = 0;
			for (unsigned channel = 0; channel < channels_; ++channel) {
				const char *at = &raw[i * frame + channel * bytes_];
				if (is_float_) {
					float value;
					std::memcpy(&value, at, sizeof value);
					sum += std::isfinite(value) ? value * 32768.0 : 0.0;
				} else // the two highest bytes are the 16-bit sample
					sum += static_cast<std::int16_t>(Number(at + bytes_ - 2, 2));
			}
			samples[i] = static_cast<std::int16_t>(std::clamp(sum / channels_, -32768.0, 32767.0));
		}
		return samples;
	}
} // namespace bb
