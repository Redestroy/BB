#include "AgentLink.h"

#include <exception>
#include <stdexcept>
#include <utility>

namespace bb::display {
	namespace {
		constexpr double kStatusTime = 0.2; // s between two questions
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

	void AgentLink::PollStatus(double now) {
		try {
			if (asked_) {
				const auto result = status_->Poll([this](const std::string &line) { lines_.push_back(line); });
				if (!result)
					return;
				asked_ = false;
				if (!result->ok)
					throw ConnectionError(result->message);
				on_status(ReadStatus(lines_));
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
			next_ = now + kRetryTime;
			on_lost();
		}
	}
} // namespace bb::display
