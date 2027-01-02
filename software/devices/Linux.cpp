#include "Linux.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cstdio>
#include <fstream>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <set>
#include <sstream>
#include <sys/statvfs.h>

namespace bb {
	namespace {
		std::string Word(const std::string &file) {
			std::string word;
			std::ifstream(file) >> word;
			return word;
		}
		std::optional<double> Number(const std::string &file) {
			double value = 0;
			return std::ifstream(file) >> value ? std::optional<double>(value) : std::nullopt;
		}

		// /proc/mounts writes a space in a path as \040.
		std::string Unescape(const std::string &text) {
			const auto octal = [](char c) { return c >= '0' && c <= '7'; };
			std::string out;
			for (std::size_t i = 0; i < text.size(); ++i)
				if (text[i] == '\\' && i + 3 < text.size() && octal(text[i + 1]) && octal(text[i + 2]) && octal(text[i + 3])) {
					out += static_cast<char>((text[i + 1] - '0') * 64 + (text[i + 2] - '0') * 8 + (text[i + 3] - '0'));
					i += 3;
				} else
					out += text[i];
			return out;
		}

		// "/proc/asound/card1/" of "hw:1,0", and the number after the comma.
		bool SoundCard(const std::string &root, const std::string &device, std::string &folder, int &output) {
			int card = 0;
			if (std::sscanf(device.c_str(), "hw:%d,%d", &card, &output) != 2)
				return false;
			folder = root + "/proc/asound/card" + std::to_string(card) + "/";
			return true;
		}
	} // namespace

	std::optional<StorageState::Amount> ReadMemory(const std::string &root) {
		std::ifstream file(root + "/proc/meminfo");
		std::optional<double> size, left;
		for (std::string line; (!size || !left) && std::getline(file, line);) {
			std::istringstream words(line);
			std::string name;
			double kilobytes = 0;
			if (!(words >> name >> kilobytes))
				continue;
			if (name == "MemTotal:")
				size = kilobytes * 1024;
			else if (name == "MemAvailable:")
				left = kilobytes * 1024;
		}
		if (!size || !left || *size <= 0)
			return std::nullopt;
		return StorageState::Amount{*size, *left};
	}

	std::optional<StorageState::Amount> ReadFileSystem(const std::string &path) {
		struct statvfs info;
		if (statvfs(path.c_str(), &info) != 0 || info.f_blocks == 0)
			return std::nullopt;
		const auto block = static_cast<double>(info.f_frsize);
		return StorageState::Amount{block * static_cast<double>(info.f_blocks), block * static_cast<double>(info.f_bavail)};
	}

	std::optional<double> DiskSize(const std::string &root, const std::string &disk) {
		const std::optional<double> sectors = Number(root + "/sys/class/block/" + disk + "/size");
		return sectors && *sectors > 0 ? std::optional<double>(*sectors * 512) : std::nullopt; // 512 for every disk
	}

	std::string MountPoint(const std::string &root, const std::string &disk) {
		std::ifstream file(root + "/proc/mounts");
		const std::string name = "/dev/" + disk;
		for (std::string line; std::getline(file, line);) {
			std::istringstream words(line);
			std::string from, to;
			if (words >> from >> to && from.compare(0, name.size(), name) == 0 &&
			    from.find_first_not_of("0123456789", name.size()) == std::string::npos) // "sda1", not "sdab"
				return Unescape(to);
		}
		return {};
	}

	LinkState::Reading ReadInterface(const std::string &root, const std::string &name) {
		LinkState::Reading link;
		const std::string folder = root + "/sys/class/net/" + name + "/";
		const std::string state = Word(folder + "operstate");
		if (state.empty()) {
			link.note = "Linux does not have it any more";
			return link;
		}
		// Some drivers do not tell the state, but do tell whether there is a carrier.
		link.up = state == "up" || (state == "unknown" && Number(folder + "carrier").value_or(0) > 0);
		if (!link.up)
			link.note = "no connection";
		if (const auto speed = Number(folder + "speed"); link.up && speed && *speed > 0)
			link.speed = speed;
		link.received = Number(folder + "statistics/rx_bytes");
		link.sent = Number(folder + "statistics/tx_bytes");
		ifaddrs *all = nullptr;
		if (getifaddrs(&all) != 0)
			return link;
		for (const ifaddrs *at = all; at; at = at->ifa_next) {
			if (!at->ifa_addr || at->ifa_addr->sa_family != AF_INET || name != at->ifa_name)
				continue;
			char text[INET_ADDRSTRLEN];
			if (inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(at->ifa_addr)->sin_addr, text, sizeof text))
				link.addresses.emplace_back(text);
		}
		freeifaddrs(all);
		return link;
	}

	std::string SoundFormat(const std::string &root, const std::string &device) {
		std::string folder;
		int output = 0;
		if (!SoundCard(root, device, folder, output))
			return {};
		// Only USB sound cards have this file: "Playback:", "Channels: 2", "Rates: 44100, 48000", then "Capture:".
		std::ifstream file(folder + "stream" + std::to_string(output));
		bool playback = false;
		int channels = 0;
		std::set<int> rates;
		for (std::string line; std::getline(file, line);) {
			std::istringstream words(line);
			std::string key;
			words >> key;
			if (key == "Playback:" || key == "Capture:")
				playback = key == "Playback:";
			else if (int count = 0; playback && key == "Channels:" && words >> count)
				channels = std::max(channels, count);
			else if (playback && key == "Rates:") // "8000 - 48000 (continuous)" is possible too
				for (std::string word; words >> word;)
					if (const int rate = std::atoi(word.c_str()); rate > 0)
						rates.insert(rate);
		}
		std::string text;
		if (channels)
			text = std::to_string(channels) + (channels == 1 ? " channel" : " channels");
		if (!rates.empty())
			text += (text.empty() ? "" : ", ") + std::to_string(*rates.begin()) +
			        (rates.size() == 1 ? "" : " to " + std::to_string(*rates.rbegin())) + " Hz";
		return text;
	}

	bool IsPlaying(const std::string &root, const std::string &device) {
		std::string folder;
		int output = 0;
		return SoundCard(root, device, folder, output) &&
		       // "closed", or lines of which the first is "state: RUNNING"
		       Word(folder + "pcm" + std::to_string(output) + "p/sub0/status") == "state:";
	}
} // namespace bb
