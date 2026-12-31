#include "Mood.h"

namespace bb::display {
	namespace {
		// A state that has begun ends only when the value is this far back, so that the face does not flicker at a limit.
		constexpr int kMargin = 3;

		// The state "value is below limit".
		bool Below(const std::optional<int> &value, int limit, bool before) {
			return value && *value < limit + (before ? kMargin : 0);
		}
	} // namespace

	bool Mood::Update(const Status &status, double now) {
		const MetricsStatus &m = status.metrics;
		cold_ = Below(m.temperature, settings_.cold, cold_);
		hot_ = m.temperature && *m.temperature > settings_.hot - (hot_ ? kMargin : 0);
		tired_ = Below(m.battery, settings_.battery, tired_);
		int stress = 0;
		for (std::size_t i = 0; i < settings_.memory.size(); ++i)
			if (Below(m.memory, settings_.memory[i], stress_ > static_cast<int>(i)))
				stress = static_cast<int>(i) + 1;
		stress_ = stress;

		// What ran before the display was started is old news. An agent that was restarted counts from 1 again.
		const bool started = !first_ && status.activity.count != 0 && status.activity.count != status_.activity.count;
		if (started) {
			command_ = status.activity.line;
			command_since_ = now;
		}
		if (!first_ && status.warnings != 0 && status.warnings != status_.warnings)
			warned_ = now;
		first_ = false;
		status_ = status;
		return started;
	}

	std::vector<std::string> Mood::Expressions(double now) const {
		std::vector<std::string> expressions{"idle"};
		if (warned_ && now - *warned_ < settings_.command_time)
			if (const std::string *face = FindCommand(settings_.faces, "warning")) {
				expressions.push_back(*face);
				return expressions;
			}
		if (!status_.face.empty()) {
			expressions.push_back(status_.face);
			return expressions;
		}
		if (stress_)
			expressions.push_back("stress" + std::to_string(stress_));
		if (cold_)
			expressions.push_back("cold");
		if (tired_)
			expressions.push_back("tired");
		if (hot_)
			expressions.push_back("hot");
		// The last command for its shortest time, then whichever still runs.
		const std::string *face = nullptr;
		if (!command_.empty() && now - command_since_ < settings_.command_time)
			face = FindCommand(settings_.faces, command_);
		for (auto line = status_.running.rbegin(); !face && line != status_.running.rend(); ++line)
			face = FindCommand(settings_.faces, *line);
		if (face)
			expressions.push_back(*face);
		return expressions;
	}
} // namespace bb::display
