#pragma once
// From BB's status to the expressions on its face, and to the view that a command asks for.
#include <optional>
#include <string>
#include <vector>

#include "Settings.h"
#include "bb/Status.h"

namespace bb::display {
	class Mood {
	  public:
		explicit Mood(const Settings &settings) : settings_(settings) {}

		// Takes a new status record. Returns true when a command was started since the last one.
		bool Update(const Status &status, double now);
		// The last command that was started.
		const std::string &Command() const { return command_; }

		// For Face::Wear, lowest first: idle, then BB's state, then the command. A warning goes over all of it.
		std::vector<std::string> Expressions(double now) const;

	  private:
		const Settings &settings_;
		Status status_;
		bool first_ = true;
		std::string command_;
		double command_since_ = 0;
		std::optional<double> warned_; // when the last warning came
		bool hot_ = false, cold_ = false, tired_ = false;
		int stress_ = 0;
	};
} // namespace bb::display
