#pragma once
// Saving a picture as a file.
#include <ctime>
#include <string>

namespace bb {
	// Where a photo goes. `wanted` is what the command names: empty for a name made of the date and time, a name or path in
	// `folder`, or a path from '/'. Without an ending it gets ".jpg". With `inside` it has to be a plain name in `folder`.
	// Throws std::runtime_error.
	std::string PhotoPath(const std::string &folder, const std::string &wanted, std::time_t taken, bool inside);

	// Writes a new file; one that is there already stays as it is. `keep_free` bytes stay free on the disk. Throws
	// std::runtime_error, and then leaves no file behind.
	void SavePhoto(const std::string &path, const std::string &jpeg, double keep_free);
} // namespace bb
