#include "Visualizers.h"

#include <algorithm>
#include <filesystem>
#include <stdexcept>

#include "bb/Agent.h"
#include "bb/ConfigFile.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		const std::map<std::string, DataKind> kKinds{
		    {"sound", DataKind::SOUND}, {"picture", DataKind::PICTURE}, {"values", DataKind::VALUES}};

		std::set<DataKind> ReadKinds(std::string value) {
			std::replace(value.begin(), value.end(), ',', ' ');
			std::set<DataKind> kinds;
			for (const std::string &word : SplitWords(value)) {
				const auto kind = kKinds.find(word);
				if (kind == kKinds.end())
					throw std::runtime_error("for is one or more of sound, picture and values");
				kinds.insert(kind->second);
			}
			return kinds;
		}
	} // namespace

	const char *Name(DataKind kind) {
		return std::find_if(kKinds.begin(), kKinds.end(), [kind](const auto &k) { return k.second == kind; })->first.c_str();
	}

	Visualizers ReadVisualizers(const Agent &agent) {
		Visualizers all;
		for (const std::string file : {"world.conf", "world.local.conf"}) {
			if (!std::filesystem::exists(agent.Path(file))) // or a config folder from before there were any
				continue;
			ReadConfigFile(agent, file, [&](const std::string &header) -> SetValue {
				const std::string start = "visualizer ";
				if (header.compare(0, start.size(), start) != 0 || SplitWords(header).size() != 2)
					throw std::runtime_error("unknown section [" + header + "]");
				// It replaces the one of the same name in the first file.
				Visualizer &visualizer = all[header.substr(start.size())] = {};
				return [&](const std::string &key, const std::string &value) {
					if (key == "for")
						visualizer.draws = ReadKinds(value);
					else
						SetTool(agent, visualizer.tool, "data", key, value);
				};
			});
		}
		for (const auto &[name, visualizer] : all)
			if (visualizer.tool.run.empty() || visualizer.draws.empty())
				throw std::runtime_error("world.conf: [visualizer " + name + "] needs 'run' and 'for'");
		for (const auto &[name, tool] : PhotoTools(agent))
			all.insert({name, {tool, {DataKind::PICTURE}}});
		return all;
	}

	std::vector<std::string> NamesFor(const Visualizers &visualizers, DataKind kind) {
		std::vector<std::string> names;
		for (const auto &[name, visualizer] : visualizers)
			if (visualizer.draws.count(kind))
				names.push_back(name);
		return names;
	}
} // namespace bb
