#include "TaskReader.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include <mrs/protocol/Parser.h>
#include <mrs/task/TaskFactory.h>

namespace bb {
	namespace {
		constexpr std::uintmax_t kMaxFile = 1024 * 1024; // bytes; reading and parsing must not hold up the agent
	}

	TaskSet TaskReader::FromText(const std::string &text, const std::string &name) const {
		const auto parsed = MRS::Protocol::Parse(text);
		if (!parsed.Ok()) {
			const auto end = text.begin() + static_cast<std::ptrdiff_t>(std::min(parsed.error->offset, text.size()));
			throw std::runtime_error("line " + std::to_string(1 + std::count(text.begin(), end, '\n')) + ": " +
			                         parsed.error->message);
		}
		const MRS::Task::TaskFactory factory(functions_);
		TaskSet set{name, {}};
		for (const auto &record : parsed.document.records) {
			if (record.kind != 'T')
				continue;
			set.tasks.push_back(factory.BuildTask(record));
			MRS::Task::AssignTreeIds(*set.tasks.back());
		}
		if (set.tasks.empty())
			throw std::runtime_error("there is no task in it");
		return set;
	}

	TaskSet TaskReader::FromFile(const std::string &path) const {
		if (!std::filesystem::is_regular_file(path))
			throw std::runtime_error("there is no file " + path);
		if (std::filesystem::file_size(path) > kMaxFile)
			throw std::runtime_error(path + " is too large for a task file");
		std::ifstream in(path, std::ios::binary);
		std::ostringstream text;
		if (!in || !(text << in.rdbuf()))
			throw std::runtime_error("cannot read " + path);
		return FromText(text.str(), std::filesystem::path(path).filename().string());
	}
} // namespace bb
