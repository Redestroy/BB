#pragma once
// Where BB's files are.
#include <string>

namespace bb {
	// The configuration (software/config): $BB_CONFIG, else ../share/bb from the running program.
	std::string DefaultConfigFolder();
	// Audio, tasks and other files that devices sent (software/network): $BB_ASSETS, else ~/bb-assets. Outside BB's own
	// folder, so that a new version of BB does not touch them.
	std::string DefaultAssetsFolder();
	// Pictures that `photo` saved: $BB_PHOTOS, else ~/bb-photos.
	std::string DefaultPhotosFolder();
} // namespace bb
