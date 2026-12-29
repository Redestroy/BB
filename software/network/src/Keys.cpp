#include "Keys.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <pwd.h>
#include <sstream>
#include <stdexcept>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

#include <mbedtls/sha256.h>

namespace bb {
	namespace {
		[[noreturn]] void Fail(const std::string &what) {
			throw std::runtime_error(what + ": " + std::strerror(errno));
		}

		std::string Hex(const unsigned char *data, std::size_t size) {
			const char *const digits = "0123456789abcdef";
			std::string text;
			for (std::size_t i = 0; i < size; ++i) {
				text += digits[data[i] >> 4];
				text += digits[data[i] & 15];
			}
			return text;
		}

		std::string Hash(const std::string &secret) {
			unsigned char hash[32];
			if (mbedtls_sha256(reinterpret_cast<const unsigned char *>(secret.data()), secret.size(), hash, 0) != 0)
				throw std::runtime_error("SHA-256 failed");
			return Hex(hash, sizeof hash);
		}

		// Two `bb key` at the same time wait for each other.
		class Lock {
		  public:
			explicit Lock(const std::string &path) : fd_(open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600)) {
				if (fd_ < 0 || flock(fd_, LOCK_EX) != 0) {
					const int error = errno;
					if (fd_ >= 0)
						close(fd_);
					errno = error;
					Fail("cannot lock " + path);
				}
			}
			~Lock() { close(fd_); }
			Lock(const Lock &) = delete;
			Lock &operator=(const Lock &) = delete;

		  private:
			int fd_;
		};
	} // namespace

	const char *Name(Level level) {
		return level == Level::CONTROL ? "control" : "watch";
	}

	std::string DefaultNetworkFolder() {
		if (const char *folder = std::getenv("BB_NETWORK"); folder && *folder)
			return folder;
		const char *home = std::getenv("HOME");
		if (!home || !*home) {
			const passwd *user = getpwuid(getuid());
			home = user ? user->pw_dir : nullptr;
		}
		if (!home || !*home)
			throw std::runtime_error("this user has no home folder; set BB_NETWORK to a folder for the keys");
		return std::string(home) + "/.config/bb/network";
	}

	void PrepareNetworkFolder(const std::string &folder) {
		struct stat info;
		if (lstat(folder.c_str(), &info) != 0) {
			std::error_code error;
			std::filesystem::create_directories(std::filesystem::path(folder).parent_path(), error);
			if (mkdir(folder.c_str(), 0700) != 0 && errno != EEXIST)
				Fail("cannot make " + folder);
			if (lstat(folder.c_str(), &info) != 0)
				Fail("cannot read " + folder);
		}
		if (!S_ISDIR(info.st_mode) || info.st_uid != geteuid() || (info.st_mode & 077))
			throw std::runtime_error(folder + " has to be a folder that only this user can open; use chmod 700");
	}

	void WritePrivateFile(const std::string &path, const std::string &text) {
		std::string temporary = path + ".XXXXXX";
		const int fd = mkostemp(temporary.data(), O_CLOEXEC); // makes it with mode 600
		if (fd < 0)
			Fail("cannot write " + path);
		std::size_t sent = 0;
		while (sent < text.size()) {
			const ssize_t n = write(fd, text.data() + sent, text.size() - sent);
			if (n < 0 && errno == EINTR)
				continue;
			if (n < 0)
				break;
			sent += static_cast<std::size_t>(n);
		}
		const bool written = sent == text.size() && fsync(fd) == 0;
		int error = errno;
		close(fd);
		if (written && rename(temporary.c_str(), path.c_str()) == 0)
			return;
		if (written)
			error = errno;
		unlink(temporary.c_str());
		errno = error;
		Fail("cannot write " + path);
	}

	std::vector<Key> KeyStore::All() const {
		std::vector<Key> keys;
		const std::string path = folder_ + "/keys";
		struct stat info;
		if (stat(path.c_str(), &info) != 0) {
			if (errno == ENOENT)
				return keys;
			Fail("cannot read " + path);
		}
		if (info.st_uid != geteuid() || (info.st_mode & 077))
			throw std::runtime_error("other users can read or change " + path + "; use chmod 600");
		std::ifstream in(path);
		if (!in)
			throw std::runtime_error("cannot read " + path);
		std::string line;
		while (std::getline(in, line)) {
			if (line.empty() || line[0] == '#')
				continue;
			std::istringstream fields(line);
			Key key;
			std::string level;
			fields >> key.name >> level >> key.hash;
			if (key.hash.size() != 64 || (level != "watch" && level != "control"))
				throw std::runtime_error("a line of " + path + " is not a key; 'bb key' writes this file");
			key.level = level == "control" ? Level::CONTROL : Level::WATCH;
			keys.push_back(std::move(key));
		}
		return keys;
	}

	std::string KeyStore::Add(const std::string &name, Level level) {
		const auto plain = [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; };
		if (name.empty() || name.size() > 40 || !std::all_of(name.begin(), name.end(), plain))
			throw std::runtime_error("the name of a key is up to 40 letters, digits, '-', '_' and '.'");
		PrepareNetworkFolder(folder_);
		const Lock lock(folder_ + "/lock");
		std::vector<Key> keys = All();
		for (const Key &key : keys)
			if (key.name == name)
				throw std::runtime_error("there is already a key '" + name + "'; remove it first");
		unsigned char random[32];
		if (getrandom(random, sizeof random, 0) != static_cast<ssize_t>(sizeof random))
			Fail("no random numbers");
		const std::string secret = "bb_" + Hex(random, sizeof random);
		keys.push_back({name, level, Hash(secret)});
		Write(keys);
		return secret;
	}

	bool KeyStore::Remove(const std::string &name) {
		PrepareNetworkFolder(folder_);
		const Lock lock(folder_ + "/lock");
		std::vector<Key> keys = All();
		const auto end = std::remove_if(keys.begin(), keys.end(), [&](const Key &key) { return key.name == name; });
		if (end == keys.end())
			return false;
		keys.erase(end, keys.end());
		Write(keys);
		return true;
	}

	std::optional<Key> KeyStore::Find(const std::string &secret) const {
		// Comparing hashes gives nothing away: how far one matches says nothing about the key.
		const std::string hash = Hash(secret);
		for (const Key &key : All())
			if (key.hash == hash)
				return key;
		return std::nullopt;
	}

	void KeyStore::Write(const std::vector<Key> &keys) const {
		std::string text = "# Keys for BB over the network. Change them with `bb key`.\n";
		for (const Key &key : keys)
			text += key.name + " " + Name(key.level) + " " + key.hash + "\n";
		WritePrivateFile(folder_ + "/keys", text);
	}
} // namespace bb
