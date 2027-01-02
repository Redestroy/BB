#pragma once
// What Linux tells about a device while it is used. Only reads files, and system calls that do not wait. `root` is put
// before /sys and /proc, as in Scan.h.
#include <optional>
#include <string>

#include "bb/DeviceState.h"

namespace bb {
	// The memory, where `left` is what programs can still get.
	std::optional<StorageState::Amount> ReadMemory(const std::string &root);
	// The file system that holds `path`, where `left` is what programs without special rights can still use.
	std::optional<StorageState::Amount> ReadFileSystem(const std::string &path);
	// The size in bytes of a disk such as "sda".
	std::optional<double> DiskSize(const std::string &root, const std::string &disk);
	// Where the first mounted part of a disk is, or empty.
	std::string MountPoint(const std::string &root, const std::string &disk);

	// A network interface such as "eth0", also one for CAN.
	LinkState::Reading ReadInterface(const std::string &root, const std::string &name);

	// Of a sound output such as "hw:1,0": "2 channels, 44100 to 48000 Hz", or empty when its driver does not tell.
	std::string SoundFormat(const std::string &root, const std::string &device);
	// Whether a program plays something on it now.
	bool IsPlaying(const std::string &root, const std::string &device);
} // namespace bb
