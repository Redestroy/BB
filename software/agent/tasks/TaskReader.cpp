#include "TaskReader.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include <mrs/protocol/Parser.h>
#include <mrs/task/TaskFactory.h>

#include "bb/TaskCommands.h"

namespace bb {
	namespace {
		constexpr std::uintmax_t kMaxFile = 1024 * 1024; // bytes; reading and parsing must not hold up the agent

		// Replaces the text of every A_RUN with its number, which is what MRS can carry.
		void NumberCommands(MRS::Protocol::Record &record, TaskCommands &commands) {
			using MRS::Protocol::Field;
			if (record.code == kRunAction)
				record.fields.at(0) = Field::MakeInt(commands.Add(record.fields.at(0).s));
			if (record.code == "A_FN" && record.fields.at(0).s == kRunAction)
				throw std::runtime_error("A_FN cannot make A_RUN: a command is a text, not a number");
			for (MRS::Protocol::Record &child : record.children) {
				if (record.code == "A_MAP" && child.code == kRunAction)
					throw std::runtime_error("A_RUN cannot be in A_MAP: a task runs one command at a time");
				NumberCommands(child, commands);
			}
		}
	} // namespace

	TaskSet TaskReader::FromText(const std::string &text, const std::string &name) const {
		auto parsed = MRS::Protocol::Parse(text);
		if (!parsed.Ok()) {
			const auto end = text.begin() + static_cast<std::ptrdiff_t>(std::min(parsed.error->offset, text.size()));
			std::string message = parsed.error->message;
			if (message == "A_RUN: expected a string")
				message = "A_RUN needs a command in \"...\"; with 'task add', put the whole task in '...'";
			throw std::runtime_error("line " + std::to_string(1 + std::count(text.begin(), end, '\n')) + ": " + message);
		}
		const MRS::Task::TaskFactory factory(functions_);
		TaskSet set{name, {}};
		for (auto &record : parsed.document.records) {
			if (record.kind != 'T')
				continue;
			NumberCommands(record, commands_);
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
