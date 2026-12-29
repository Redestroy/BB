#pragma once
// The assets folder: audio, tasks and other files that a device sends to BB. Only bb-network writes there.
#include <cstdint>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace bb {
	struct Asset {
		std::string path; // from the assets folder, with '/'
		std::uint64_t size = 0;
		std::string hash; // SHA-256 in hexadecimal
	};

	struct AssetLimits {
		std::uint64_t file = 50 * 1024 * 1024;   // bytes in one file
		std::uint64_t total = 200 * 1024 * 1024; // bytes in all files
		std::uint64_t free = 300 * 1024 * 1024;  // bytes that stay free on the SD card
	};

	// A request that cannot be done, with the HTTP status for it.
	struct AssetError : std::runtime_error {
		AssetError(int s, const std::string &message) : std::runtime_error(message), status(s) {}
		int status;
	};

	class AssetStore {
	  public:
		explicit AssetStore(std::string folder, AssetLimits limits = {}) : folder_(std::move(folder)), limits_(limits) {}

		// All files, in the order of their paths. Hidden files and links are left out.
		std::vector<Asset> List();
		// Deletes a file, and the folders that are empty after it. Throws AssetError.
		void Remove(const std::string &path);

		// Receives one file. It takes the place of an old one only when it is complete, in one step: a reader sees the
		// old file or the new one, and an upload that breaks off changes nothing. One upload at a time.
		class Upload {
		  public:
			// Throws AssetError, as Write and Finish do.
			Upload(AssetStore &store, const std::string &path);
			~Upload();
			Upload(const Upload &) = delete;
			Upload &operator=(const Upload &) = delete;

			void Write(const char *data, std::size_t size);
			Asset Finish();

		  private:
			AssetStore &store_;
			const std::string path_, temporary_;
			std::unique_lock<std::mutex> lock_;
			std::uint64_t size_ = 0, room_ = 0;
			int fd_ = -1;
		};

	  private:
		struct Known {
			std::uint64_t size;
			std::int64_t time;
			std::string hash;
		};
		// Throws AssetError unless it is a path of plain names inside the folder, without links on the way.
		void Check(const std::string &path) const;

		const std::string folder_;
		const AssetLimits limits_;
		std::mutex upload_mutex_, known_mutex_;
		std::map<std::string, Known> known_; // hashes, so that a file is read again only after a change
	};
} // namespace bb
