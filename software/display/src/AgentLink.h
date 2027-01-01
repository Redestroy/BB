#pragma once
// The connections to the agent: one that keeps asking for the status, and one for every typed command that runs.
// Nothing here waits, so that the face keeps moving.
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "bb/Client.h"
#include "bb/Picture.h"

namespace bb::display {
	class AgentLink {
	  public:
		explicit AgentLink(std::string socket) : socket_(std::move(socket)) {}

		std::function<void(const Status &status)> on_status;
		std::function<void()> on_lost;                               // the agent cannot be reached; called with every try
		std::function<void(const ShownPicture &picture)> on_picture; // after a new `look`
		std::function<void(int id, const std::string &line)> on_output;
		std::function<void(int id, const Result &result)> on_result;

		// What comes of the command from Watch.
		std::function<void(const std::string &query, const std::vector<std::string> &lines, const Result &result)> on_answer;

		// A command that only reads, to run again and again, or nothing.
		void Watch(const std::string &query);

		// Starts a command, and returns its number. What comes of it is told by Poll.
		int Run(const std::string &line);
		// Ends the command that was started last and still runs. False when there is none.
		bool CancelLast();
		void Poll(double now);

	  private:
		struct Running {
			int id;
			std::unique_ptr<Client> client;
		};
		void PollStatus(double now);
		void PollPicture();
		void PollWatched(double now);

		std::string socket_;
		std::unique_ptr<Client> status_;
		std::vector<std::string> lines_;
		bool asked_ = false;
		double next_ = 0;
		std::optional<int> looks_; // in the last status; empty until there is one
		std::unique_ptr<Client> picture_;
		std::vector<std::string> picture_lines_;
		std::string watched_, asking_; // and the one that runs, or nothing
		std::unique_ptr<Client> watcher_;
		std::vector<std::string> watched_lines_;
		double next_watch_ = 0;
		std::vector<Running> running_;
		std::vector<std::pair<int, Result>> ended_; // to tell in the next Poll
		int last_id_ = 0;
	};
} // namespace bb::display
