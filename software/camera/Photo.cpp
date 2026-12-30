#include "Photo.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace bb {
	namespace {
		[[noreturn]] void Fail(const std::string &path, int error) {
			throw std::runtime_error("cannot save " + path + ": " + std::strerror(error));
		}
	} // namespace

	std::string PhotoPath(const std::string &folder, const std::string &wanted, std::time_t taken, bool inside) {
		if (wanted.empty()) {
			std::tm parts{};
			char name[32];
			localtime_r(&taken, &parts);
			std::strftime(name, sizeof name, "%Y-%m-%d_%H-%M-%S", &parts);
			std::string path = folder + "/" + name + ".jpg";
			std::error_code error;
			for (int i = 2; std::filesystem::exists(path, error); ++i)
				path = folder + "/" + name + "_" + std::to_string(i) + ".jpg";
			return path;
		}
		const std::string prefix = "photos/"; // as in the paths of other commands
		const std::string path = wanted.compare(0, prefix.size(), prefix) == 0 ? wanted.substr(prefix.size()) : wanted;
		const std::size_t slash = path.rfind('/');
		const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
		if (inside && slash != std::string::npos)
			throw std::runtime_error(
			    "a command from the network saves photos only in the photos folder, so give a name without '/'");
		if (name.empty() || name[0] == '.')
			throw std::runtime_error("'" + wanted + "' is no name for a photo");
		std::string ending = std::filesystem::path(name).extension().string();
		std::transform(ending.begin(), ending.end(), ending.begin(),
		               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (!ending.empty() && ending != ".jpg" && ending != ".jpeg")
			throw std::runtime_error("photos are .jpg files, not " + ending);
		return (path[0] == '/' ? "" : folder + "/") + path + (ending.empty() ? ".jpg" : "");
	}

	void SavePhoto(const std::string &path, const std::string &jpeg, double keep_free) {
		const std::string folder = path.substr(0, path.rfind('/') + 1);
		struct statvfs disk;
		if (statvfs(folder.c_str(), &disk) != 0)
			Fail(path, errno);
		const double free = static_cast<double>(disk.f_bavail) * static_cast<double>(disk.f_frsize);
		if (free - static_cast<double>(jpeg.size()) < keep_free)
			throw std::runtime_error("no photo saved: less than " + std::to_string(static_cast<long>(keep_free / 1e6)) +
			                         " MB would stay free on the disk");
		const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
		if (file < 0)
			Fail(path, errno);
		int error = 0;
		for (std::size_t done = 0; done < jpeg.size() && !error;) {
			const ssize_t n = write(file, jpeg.data() + done, jpeg.size() - done);
			if (n >= 0)
				done += static_cast<std::size_t>(n);
			else if (errno != EINTR)
				error = errno;
		}
		if (close(file) != 0 && !error)
			error = errno;
		if (error) {
			unlink(path.c_str());
			Fail(path, error);
		}
	}
} // namespace bb
