#include "bb/Config.h"

#include <cstdlib>
#include <pwd.h>
#include <unistd.h>

namespace bb {
	namespace {
		std::string HomeFolder(const char *variable, const std::string &name) {
			if (const char *folder = std::getenv(variable); folder && *folder)
				return folder;
			const char *home = std::getenv("HOME");
			if (!home || !*home) {
				const passwd *user = getpwuid(getuid());
				home = user ? user->pw_dir : "";
			}
			return std::string(home) + "/" + name;
		}
	} // namespace

	std::string DefaultConfigFolder() {
		if (const char *folder = std::getenv("BB_CONFIG"); folder && *folder)
			return folder;
		char path[4096];
		const ssize_t n = readlink("/proc/self/exe", path, sizeof path);
		std::string program(path, n > 0 ? static_cast<std::size_t>(n) : 0);
		program.erase(program.rfind('/') + 1);
		return program + "../share/bb";
	}

	std::string DefaultAssetsFolder() {
		return HomeFolder("BB_ASSETS", "bb-assets");
	}

	std::string DefaultPhotosFolder() {
		return HomeFolder("BB_PHOTOS", "bb-photos");
	}
} // namespace bb
