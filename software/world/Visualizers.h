#pragma once
// The programs that draw what BB is aware of: those of world.conf, and for pictures also those of `investigate`.
#include <map>
#include <set>
#include <string>

#include "../camera/Tool.h"

namespace bb {
	// What a program can draw: sound as a wav file, a picture as a jpg file, or numbers over time as a csv file.
	enum class DataKind { SOUND, PICTURE, VALUES };
	const char *Name(DataKind kind);

	struct Visualizer {
		ToolSettings tool;
		std::set<DataKind> draws;
	};
	using Visualizers = std::map<std::string, Visualizer>;

	// From world.conf, and world.local.conf over it. Throws std::runtime_error.
	Visualizers ReadVisualizers(const Agent &agent);
	// The names of those for this data.
	std::vector<std::string> NamesFor(const Visualizers &visualizers, DataKind kind);
} // namespace bb
