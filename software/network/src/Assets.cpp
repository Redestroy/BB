#include "Assets.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <mbedtls/sha256.h>

#include "Keys.h"

namespace bb {
	namespace {
		namespace fs = std::filesystem;
		constexpr std::size_t kMaxPath = 200;          // bytes
		constexpr const char *kTemporary = "/.upload"; // hidden, so no asset can have this name

		[[noreturn]] void Fail(const std::string &what) {
			throw std::runtime_error(what + ": " + std::strerror(errno));
		}

		std::string HashFile(const std::string &path) {
			const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
			if (fd < 0)
				Fail("cannot read " + path);
			mbedtls_sha256_context context;
			mbedtls_sha256_init(&context);
			bool ok = mbedtls_sha256_starts(&context, 0) == 0;
			unsigned char data[16 * 1024], hash[32];
			ssize_t n = 0;
			while (ok && ((n = read(fd, data, sizeof data)) > 0 || (n < 0 && errno == EINTR)))
				if (n > 0)
					ok = mbedtls_sha256_update(&context, data, static_cast<std::size_t>(n)) == 0;
			ok = ok && n == 0 && mbedtls_sha256_finish(&context, hash) == 0;
			mbedtls_sha256_free(&context);
			close(fd);
			if (!ok)
				throw std::runtime_error("cannot read " + path);
			return Hex(hash, sizeof hash);
		}
	} // namespace

	void AssetStore::Check(const std::string &path) const {
		const auto refuse = [] {
			throw AssetError(400, "a path is made of names with '/' between them; no name starts with '.', and it is at most " +
			                          std::to_string(kMaxPath) + " bytes long");
		};
		if (path.empty() || path.size() > kMaxPath || path.back() == '/')
			refuse();
		for (const char c : path)
			if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f || c == '\\')
				refuse();
		std::string place = folder_;
		for (std::size_t start = 0; start < path.size();) {
			const std::size_t end = std::min(path.find('/', start), path.size());
			if (end == start || path[start] == '.')
				refuse();
			place += "/" + path.substr(start, end - start);
			struct stat info;
			if (lstat(place.c_str(), &info) == 0) {
				const bool last = end == path.size();
				if (last && S_ISDIR(info.st_mode))
					throw AssetError(409, path + " is a folder on BB");
				if (!last && !S_ISDIR(info.st_mode))
					throw AssetError(409, path.substr(0, end) + " is not a folder on BB");
			}
			start = end + 1;
		}
	}

	std::vector<Asset> AssetStore::List() {
		std::vector<Asset> assets;
		std::map<std::string, Known> known;
		{
			const std::lock_guard<std::mutex> lock(known_mutex_);
			known = known_;
		}
		std::map<std::string, Known> now;
		std::error_code error;
		// Links to folders are not followed.
		for (fs::recursive_directory_iterator it(folder_, error), end; !error && it != end; it.increment(error)) {
			const std::string full = it->path().string();
			struct stat info;
			if (it->path().filename().string()[0] == '.') {
				it.disable_recursion_pending();
				continue;
			}
			if (lstat(full.c_str(), &info) != 0 || !S_ISREG(info.st_mode))
				continue;
			const std::string path = it->path().lexically_relative(folder_).generic_string();
			const auto size = static_cast<std::uint64_t>(info.st_size);
			const std::int64_t time = std::int64_t{info.st_mtim.tv_sec} * 1000000000 + info.st_mtim.tv_nsec;
			const auto old = known.find(path);
			const bool same = old != known.end() && old->second.size == size && old->second.time == time;
			const std::string hash = same ? old->second.hash : HashFile(full);
			now[path] = {size, time, hash};
			assets.push_back({path, size, hash});
		}
		if (error && error != std::errc::no_such_file_or_directory)
			throw std::runtime_error("cannot read " + folder_ + ": " + error.message());
		{
			const std::lock_guard<std::mutex> lock(known_mutex_);
			known_ = std::move(now);
		}
		std::sort(assets.begin(), assets.end(), [](const Asset &a, const Asset &b) { return a.path < b.path; });
		return assets;
	}

	void AssetStore::Remove(const std::string &path) {
		const std::lock_guard<std::mutex> lock(upload_mutex_); // an upload may be about to use the folder
		Check(path);
		if (unlink((folder_ + "/" + path).c_str()) != 0) {
			if (errno == ENOENT)
				throw AssetError(404, "BB has no asset " + path);
			Fail("cannot delete " + path);
		}
		for (std::size_t end = path.rfind('/'); end != std::string::npos && end > 0; end = path.rfind('/', end - 1))
			if (rmdir((folder_ + "/" + path.substr(0, end)).c_str()) != 0)
				break; // not empty
	}

	AssetStore::Upload::Upload(AssetStore &store, const std::string &path)
	    : store_(store), path_(path), temporary_(store.folder_ + kTemporary), lock_(store.upload_mutex_, std::try_to_lock) {
		if (!lock_)
			throw AssetError(503, "another file is being sent to BB; try again");
		store.Check(path);
		std::error_code error;
		fs::create_directories(store.folder_, error);
		if (error)
			throw std::runtime_error("cannot make " + store.folder_ + ": " + error.message());

		std::uint64_t used = 0;
		for (const Asset &asset : store.List())
			used += asset.path == path ? 0 : asset.size;
		room_ = store.limits_.total - std::min(store.limits_.total, used);
		struct statvfs disk;
		if (statvfs(store.folder_.c_str(), &disk) != 0)
			Fail("cannot read the free space for " + store.folder_);
		const std::uint64_t free = std::uint64_t{disk.f_bavail} * disk.f_frsize;
		room_ = std::min(room_, free - std::min(free, store.limits_.free));

		fd_ = open(temporary_.c_str(), O_CREAT | O_TRUNC | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0644);
		if (fd_ < 0)
			Fail("cannot write in " + store.folder_);
	}

	AssetStore::Upload::~Upload() {
		if (fd_ < 0)
			return;
		close(fd_);
		unlink(temporary_.c_str()); // nothing is there after Finish
	}

	void AssetStore::Upload::Write(const char *data, std::size_t size) {
		size_ += size;
		if (size_ > store_.limits_.file)
			throw AssetError(413, "a file can have at most " + std::to_string(store_.limits_.file / 1024 / 1024) + " MB");
		if (size_ > room_)
			throw AssetError(507, "BB has no room for this file; its assets can take " +
			                          std::to_string(store_.limits_.total / 1024 / 1024) + " MB, and " +
			                          std::to_string(store_.limits_.free / 1024 / 1024) + " MB of the SD card stay free");
		while (size > 0) {
			const ssize_t n = write(fd_, data, size);
			if (n < 0 && errno == EINTR)
				continue;
			if (n < 0)
				Fail("cannot write " + path_);
			data += n;
			size -= static_cast<std::size_t>(n);
		}
	}

	Asset AssetStore::Upload::Finish() {
		if (fsync(fd_) != 0)
			Fail("cannot write " + path_);
		const Asset asset{path_, size_, HashFile(temporary_)};
		const std::string full = store_.folder_ + "/" + path_;
		std::error_code error;
		fs::create_directories(fs::path(full).parent_path(), error);
		if (error)
			throw std::runtime_error("cannot make the folder of " + path_ + ": " + error.message());
		if (rename(temporary_.c_str(), full.c_str()) != 0)
			Fail("cannot write " + path_);
		return asset;
	}
} // namespace bb
