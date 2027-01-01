#include "bb/CommandRunner.h"

#include <algorithm>
#include <stdexcept>

#include "bb/Text.h"

namespace bb {
	namespace {
		// The words of a command line. After a command that takes free text, quotes and apostrophes are part of the text.
		// Only `bb run` quotes it, because it joins the words that the shell made; elsewhere the text can be in quotes as
		// a whole.
		std::vector<std::string> Words(const CommandRegistry &commands, const std::string &line, Source source) {
			const char *const space = " \t\r\n";
			const std::size_t start = std::min(line.find_first_not_of(space), line.size());
			const std::size_t end = std::min(line.find_first_of(space, start), line.size());
			const std::size_t text = std::min(line.find_first_not_of(space, end), line.size());
			const auto command = commands.All().find(line.substr(start, end - start));
			if (command == commands.All().end() || !command->second.free_text || text == line.size())
				return SplitWords(line);
			const bool quoted = line[text] == '"' || line[text] == '\'';
			if (source == Source::CLI || quoted) {
				try {
					return SplitWords(line);
				} catch (const std::invalid_argument &) {
				}
			}
			return {command->first, line.substr(text, line.find_last_not_of(space) - text + 1)};
		}
	} // namespace

	std::uint64_t CommandRunner::Run(const Request &request, Print print, Done done) {
		const std::string &line = request.line;
		const Source source = request.source;
		const std::uint64_t id = next_id_++;
		Call call;
		call.source = source;
		call.text = request.text;
		call.network = request.network;
		call.read_only = request.read_only;
		call.print = [print = std::move(print)](const std::string &text) {
			if (!print)
				return;
			for (const std::string &clean : CleanLines(text))
				print(clean);
		};
		const Command *command = nullptr;
		Outcome outcome = Result::Error("no command given");
		try {
			const std::vector<std::string> words = Words(commands_, line, source);
			command = commands_.Find(words, call.args);
			if (command && source == Source::TASK && !command->in_tasks)
				outcome = Result::Error("a task cannot use '" + command->name + "'");
			else if (command && request.read_only && !command->query)
				outcome = Result::Error(kReadOnly);
			else if (command) {
				if (!command->quiet) {
					++counts_[source];
					++status_.activity.count;
					status_.activity.line = CleanLine(line);
				}
				outcome = command->run(call);
			} else if (!words.empty())
				outcome = Result::Error("unknown command '" + words[0] + "'; 'help' lists the commands");
		} catch (const std::exception &e) {
			outcome = Result::Error(e.what());
		}
		const bool query = command && command->query;
		if (auto *job = std::get_if<std::unique_ptr<Job>>(&outcome)) {
			if (*job) {
				running_.emplace(
				    id, Entry{command->name, line, source, query, std::move(call.print), std::move(done), std::move(*job)});
				UpdateRunning();
				return id;
			}
			outcome = Result::Error("the command started nothing");
		}
		Result result = std::get<Result>(outcome);
		result.message = CleanLine(result.message);
		Report(line, source, query, result);
		if (done)
			done(result);
		return id;
	}

	bool CommandRunner::Cancel(std::uint64_t id) {
		if (!running_.count(id))
			return false;
		Finish(id, Result::Error("cancelled"));
		return true;
	}

	void CommandRunner::CancelAll() {
		while (!running_.empty())
			Cancel(running_.begin()->first);
	}

	std::vector<std::uint64_t> CommandRunner::Running(const std::string &command) const {
		std::vector<std::uint64_t> ids;
		for (const auto &entry : running_)
			if (entry.second.name == command)
				ids.push_back(entry.first);
		return ids;
	}

	void CommandRunner::Poll() {
		std::vector<std::uint64_t> ids; // jobs and callbacks can start and cancel commands
		for (const auto &entry : running_)
			ids.push_back(entry.first);
		for (const std::uint64_t id : ids) {
			const auto it = running_.find(id);
			if (it == running_.end())
				continue;
			const std::shared_ptr<Job> job = it->second.job;
			const Print print = it->second.print;
			std::optional<Result> result;
			try {
				result = job->Poll(print);
			} catch (const std::exception &e) {
				result = Result::Error(e.what());
			}
			if (result && running_.count(id))
				Finish(id, *result);
		}
	}

	std::uint64_t CommandRunner::Count(Source source) const {
		const auto count = counts_.find(source);
		return count == counts_.end() ? 0 : count->second;
	}

	void CommandRunner::Finish(std::uint64_t id, const Result &result) {
		const auto it = running_.find(id);
		Entry ended = std::move(it->second);
		running_.erase(it);
		ended.job.reset();
		UpdateRunning();
		const Result clean{result.ok, CleanLine(result.message)};
		Report(ended.line, ended.source, ended.query, clean);
		if (ended.done)
			ended.done(clean);
	}

	void CommandRunner::Report(const std::string &line, Source source, bool query, const Result &result) {
		if (!query)
			status_.last_command = {CleanLine(line), Name(source), result.ok, result.message};
	}

	void CommandRunner::UpdateRunning() {
		status_.running.clear();
		for (const auto &entry : running_)
			if (!entry.second.query)
				status_.running.push_back(CleanLine(entry.second.line));
	}
} // namespace bb
