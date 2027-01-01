#include "bb/WavFile.h"

namespace bb {
	std::string WavFile(int rate, const std::vector<std::int16_t> &sound) {
		std::string file;
		const auto number = [&file](std::size_t value, int bytes) {
			for (int i = 0; i < bytes; ++i)
				file += static_cast<char>(value >> (8 * i) & 0xFF);
		};
		const std::size_t size = sound.size() * 2, samples = static_cast<std::size_t>(rate);
		file.reserve(size + 44);
		file += "RIFF";
		number(size + 36, 4);
		file += "WAVEfmt ";
		number(16, 4);
		number(1, 2); // plain samples
		number(1, 2); // channel
		number(samples, 4);
		number(samples * 2, 4);
		number(2, 2);
		number(16, 2);
		file += "data";
		number(size, 4);
		for (const std::int16_t sample : sound)
			number(static_cast<std::uint16_t>(sample), 2);
		return file;
	}
} // namespace bb
