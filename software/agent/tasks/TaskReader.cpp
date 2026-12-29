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
		// Replaces the text of every A_RUN with its number, which is what MRS can carry.
		void NumberCommands(MRS::Protocol::Record &record, TaskCommands &commands, bool network) {
			using MRS::Protocol::Field;
			if (record.code == kRunAction)
				record.fields.at(0) = Field::MakeInt(commands.Add(record.fields.at(0).s, network));
			if (record.code == "A_FN" && record.fields.at(0).s == kRunAction)
				throw std::runtime_error("A_FN cannot make A_RUN: a command is a text, not a number");
			for (MRS::Protocol::Record &child : record.children) {
				if (record.code == "A_MAP" && child.code == kRunAction)
					throw std::runtime_error("A_RUN cannot be in A_MAP: a task runs one command at a time");
				NumberCommands(child, commands, network);
			}
		}

		// The records of an MRS text.
		std::vector<MRS::Protocol::Record> Parse(const std::string &text) {
			auto parsed = MRS::Protocol::Parse(text);
			if (!parsed.Ok()) {
				const auto end = text.begin() + static_cast<std::ptrdiff_t>(std::min(parsed.error->offset, text.size()));
				std::string message = parsed.error->message;
				if (message == "A_RUN: expected a string")
					message = "A_RUN needs a command in \"...\"; with 'task add', put the whole task in '...'";
				throw std::runtime_error("line " + std::to_string(1 + std::count(text.begin(), end, '\n')) + ": " + message);
			}
			return std::move(parsed.document.records);
		}

		std::string ReadText(const std::string &path) {
			if (!std::filesystem::is_regular_file(path))
				throw std::runtime_error("there is no file " + path);
			if (std::filesystem::file_size(path) > kMaxText)
				throw std::runtime_error(path + " is too large; the limit is " + std::to_string(kMaxText / 1024 / 1024) + " MB");
			std::ifstream in(path, std::ios::binary);
			std::ostringstream text;
			if (!in || !(text << in.rdbuf()))
				throw std::runtime_error("cannot read " + path);
			return text.str();
		}
	} // namespace

	TaskSet TaskReader::FromText(const std::string &text, const std::string &name, bool network) const {
		const MRS::Task::TaskFactory factory(functions_);
		TaskSet set{name, {}};
		for (auto &record : Parse(text)) {
			if (record.kind != 'T')
				continue;
			NumberCommands(record, commands_, network);
			set.tasks.push_back(factory.BuildTask(record));
			MRS::Task::AssignTreeIds(*set.tasks.back());
		}
		if (set.tasks.empty())
			throw std::runtime_error("there is no task in it");
		return set;
	}

	TaskSet TaskReader::FromFile(const std::string &path, bool network) const {
		return FromText(ReadText(path), std::filesystem::path(path).filename().string(), network);
	}

	std::vector<MRS::Task::BehaviourEntry> TaskReader::BehavioursFromFile(const std::string &path, bool network) const {
		const MRS::Task::TaskFactory factory(functions_);
		std::vector<MRS::Task::BehaviourEntry> entries;
		// As BehaviourLibrary::Populate, which cannot take the text of an A_RUN.
		for (auto &record : Parse(ReadText(path))) {
			if (record.code != "B_E")
				continue;
			const auto &fields = record.fields;
			MRS::Task::BehaviourEntry entry{fields.at(0).s, fields.at(1).s, fields.at(2).s, fields.at(3).n, nullptr};
			try {
				NumberCommands(record, commands_, network);
				entry.behaviour = factory.BuildTask(record.children.at(fields.at(4).ref));
			} catch (const std::exception &e) {
				throw std::runtime_error("behaviour " + entry.name + ": " + e.what());
			}
			entries.push_back(std::move(entry));
		}
		if (entries.empty())
			throw std::runtime_error("there is no behaviour in it");
		return entries;
	}
} // namespace bb
