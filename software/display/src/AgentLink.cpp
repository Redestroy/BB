#include "AgentLink.h"

#include <exception>
#include <stdexcept>
#include <utility>

namespace bb::display {
	namespace {
		constexpr double kStatusTime = 0.2; // s between two questions
		constexpr double kWatchTime = 0.5;  // s between two runs of what is watched
		constexpr double kRetryTime = 1.0;  // s between two tries to connect
		constexpr std::size_t kMostRunning = 8;
	} // namespace

	int AgentLink::Run(const std::string &line) {
		const int id = ++last_id_;
		try {
			if (running_.size() >= kMostRunning)
				throw std::runtime_error("too many commands are running; Ctrl-C ends the last one");
			auto client = std::make_unique<Client>(Source::KEYBOARD, socket_);
			client->Start(line);
			running_.push_back({id, std::move(client)});
		} catch (const std::exception &e) {
			ended_.emplace_back(id, Result::Error(e.what()));
		}
		return id;
	}

	bool AgentLink::CancelLast() {
		if (running_.empty())
			return false;
		ended_.emplace_back(running_.back().id, Result::Error("cancelled"));
		running_.pop_back(); // the agent cancels the command of a connection that closes
		return true;
	}

	void AgentLink::Poll(double now) {
		PollStatus(now);
		PollPicture();
		PollWatched(now);
		for (std::size_t i = 0; i < running_.size();) {
			const int id = running_[i].id;
			std::optional<Result> result;
			try {
				result = running_[i].client->Poll([&](const std::string &line) { on_output(id, line); });
			} catch (const std::exception &e) {
				result = Result::Error(e.what());
			}
			if (!result) {
				++i;
				continue;
			}
			ended_.emplace_back(id, *result);
			running_.erase(running_.begin() + static_cast<std::ptrdiff_t>(i));
		}
		for (const auto &[id, result] : std::exchange(ended_, {}))
			on_result(id, result);
	}

	void AgentLink::Watch(const std::string &query) {
		if (query == watched_)
			return;
		watched_ = query;
		next_watch_ = 0; // at once
		if (query.empty())
			watcher_.reset(), asking_.clear();
	}

	void AgentLink::PollWatched(double now) {
		try {
			if (!asking_.empty()) {
				const auto result = watcher_->Poll([this](const std::string &line) { watched_lines_.push_back(line); });
				if (!result)
					return;
				on_answer(std::exchange(asking_, {}), watched_lines_, *result);
			}
			if (watched_.empty() || now < next_watch_)
				return;
			next_watch_ = now + kWatchTime;
			if (!watcher_)
				watcher_ = std::make_unique<Client>(Source::KEYBOARD, socket_);
			watched_lines_.clear();
			watcher_->Start(watched_);
			asking_ = watched_;
		} catch (const std::exception &) { // the agent has gone, which PollStatus tells
			watcher_.reset();
			asking_.clear();
			next_watch_ = now + kRetryTime;
		}
	}

	void AgentLink::PollPicture() {
		if (!picture_)
			return;
		try {
			const auto result = picture_->Poll([this](const std::string &line) { picture_lines_.push_back(line); });
			if (!result)
				return;
			picture_.reset();
			if (result->ok)
				on_picture(ReadShown(picture_lines_));
		} catch (const std::exception &) { // the agent has gone, which PollStatus tells
			picture_.reset();
		}
	}

	void AgentLink::PollStatus(double now) {
		try {
			if (asked_) {
				const auto result = status_->Poll([this](const std::string &line) { lines_.push_back(line); });
				if (!result)
					return;
				asked_ = false;
				if (!result->ok)
					throw ConnectionError(result->message);
				const Status status = ReadStatus(lines_);
				// What was looked at before the display was started is old news.
				if (looks_ && status.looks != *looks_ && status.looks != 0) {
					picture_lines_.clear();
					picture_ = std::make_unique<Client>(Source::KEYBOARD, socket_);
					picture_->Start("look raw");
				}
				looks_ = status.looks;
				on_status(status);
			}
			if (now < next_)
				return;
			if (!status_)
				status_ = std::make_unique<Client>(Source::KEYBOARD, socket_);
			lines_.clear();
			status_->Start("status raw");
			asked_ = true;
			next_ = now + kStatusTime;
		} catch (const ConnectionError &) {
			status_.reset();
			asked_ = false;
			looks_.reset();
			next_ = now + kRetryTime;
			on_lost();
		}
	}
} // namespace bb::display
