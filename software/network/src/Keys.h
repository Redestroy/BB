#pragma once
// The keys of the devices that may use BB over the network.
//
// The folder, ~/.config/bb/network, also holds the certificate. The file `keys` in it has one line for each key,
// `<name> <level> <SHA-256 of the key>`: a key itself is random and is shown only once, when it is made.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace bb {
	enum class Level { WATCH, CONTROL };
	const char *Name(Level level);

	struct Key {
		std::string name;
		Level level = Level::WATCH;
		std::string hash; // SHA-256 in hexadecimal
	};

	// $BB_NETWORK, else ~/.config/bb/network.
	std::string DefaultNetworkFolder();
	// Makes the folder if it is missing. Throws std::runtime_error, also when others can read or change what is in it.
	void PrepareNetworkFolder(const std::string &folder);
	// Writes a file that only this user can read, in one step: a reader sees the old file or the new one.
	void WritePrivateFile(const std::string &path, const std::string &text);

	std::string Hex(const unsigned char *data, std::size_t size);

	class KeyStore {
	  public:
		explicit KeyStore(std::string folder) : folder_(std::move(folder)) {}

		// All of these read the file anew, so a change counts at once. They throw std::runtime_error.
		std::vector<Key> All() const;
		// Makes a key and returns it. The name is made of letters, digits, '-', '_' and '.', and not in use.
		std::string Add(const std::string &name, Level level);
		// False when there is no such key.
		bool Remove(const std::string &name);
		// The entry of a key that a device sent.
		std::optional<Key> Find(const std::string &secret) const;

	  private:
		void Write(const std::vector<Key> &keys) const;

		std::string folder_;
	};
} // namespace bb
