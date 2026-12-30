#include "bb/KeyFile.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

#include "bb/Text.h"

namespace bb {
	std::vector<std::pair<std::string, std::string>> ReadKeyFile(const std::string &path) {
		struct stat info;
		if (stat(path.c_str(), &info) != 0)
			throw std::runtime_error("cannot read the key file " + path + ": " + std::strerror(errno));
		if (!S_ISREG(info.st_mode))
			throw std::runtime_error("the key file " + path + " is not a file");
		if ((info.st_uid != getuid() && info.st_uid != 0) || (info.st_mode & 077) != 0)
			throw std::runtime_error("other users can read or change the key file " + path + "; use chmod 600");
		std::ifstream file(path);
		std::ostringstream text;
		if (!file || (info.st_size > 0 && !(text << file.rdbuf())))
			throw std::runtime_error("cannot read the key file " + path);
		std::vector<std::pair<std::string, std::string>> headers;
		for (const std::string &line : CleanLines(text.str())) {
			if (line.empty())
				continue;
			const std::size_t colon = line.find(':');
			if (colon == 0 || colon == std::string::npos || line.find_first_of(" \t") < colon)
				throw std::runtime_error("the key file " + path + " needs lines like 'Authorization: Bearer KEY'");
			std::string value = line.substr(colon + 1);
			value.erase(0, std::min(value.find_first_not_of(" \t"), value.size()));
			value.erase(value.find_last_not_of(" \t") + 1);
			headers.emplace_back(line.substr(0, colon), value);
		}
		if (headers.empty())
			throw std::runtime_error("the key file " + path + " is empty");
		return headers;
	}
} // namespace bb
