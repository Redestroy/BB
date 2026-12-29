#pragma once
// Where BB's configuration is (software/config).
#include <string>

namespace bb {
	// $BB_CONFIG, else ../share/bb from the running program.
	std::string DefaultConfigFolder();
} // namespace bb
