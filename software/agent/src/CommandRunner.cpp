#include "bb/CommandRunner.h"

#include <stdexcept>

#include "bb/Text.h"

namespace bb {
	std::uint64_t CommandRunner::Run(const Request &request, Print print, Done done) {
		const std::string &line = request.line;
		const Source source = request.source;
		const std::uint64_t id = next_id_++;
		Call call;
		call.source = source;
		call.text = request.text;
		call.network = request.network;
		call.print = [print = std::move(print)](const std::string &text) {
			if (!print)
				return;
			for (const std::string &clean : CleanLines(text))
				print(clean);
		};
		const Command *command = nullptr;
		Outcome outcome = Result::Error("no command given");
		try {
			const std::vector<std::string> words = SplitWords(line);
			command = commands_.Find(words, call.args);
			if (command && source == Source::TASK && !command->in_tasks)
				outcome = Result::Error("a task cannot use '" + command->name + "'");
			else if (command && request.read_only && !command->query)
				outcome = Result::Error(kReadOnly);
			else if (command) {
				if (!command->quiet) {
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
				running_.emplace(id, Running{line, source, query, std::move(call.print), std::move(done), std::move(*job)});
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

	void CommandRunner::Finish(std::uint64_t id, const Result &result) {
		const auto it = running_.find(id);
		Running ended = std::move(it->second);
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
