#include "Records.h"

#include <algorithm>

namespace bb {
	namespace {
		constexpr std::size_t kTimes = 21;    // views whose times are kept
		constexpr std::size_t kLeastGaps = 8; // for a rate
		constexpr double kUneven = 3;         // times the usual gap that three of four gaps are below
		constexpr double kLateGaps = 5;       // usual gaps without a view that are late, but at least
		constexpr double kLate = 3;           // s
		constexpr double kStuck = 5;          // s
		constexpr std::size_t kMostValues = 16;
		constexpr double kPast = 60;              // s of numbers that are kept, but no more than
		constexpr std::size_t kMostPast = 1200;   // views
		constexpr std::size_t kMostChanges = 512; // of a field

		// The usual time between two views.
		std::optional<double> UsualGap(const std::deque<double> &times) {
			std::vector<double> gaps;
			for (std::size_t i = 1; i < times.size(); ++i)
				gaps.push_back(times[i] - times[i - 1]);
			if (gaps.size() < kLeastGaps)
				return std::nullopt;
			std::sort(gaps.begin(), gaps.end());
			const double usual = gaps[gaps.size() / 2];
			return usual > 0 && gaps[gaps.size() * 3 / 4] <= kUneven * usual ? std::optional<double>(usual) : std::nullopt;
		}
	} // namespace

	void ViewRecord::Add(const MRS::Environment::View &view, double t, std::optional<std::size_t> print) {
		// After a pause it can begin with what it ended with.
		if (times_.empty() || !print || print != print_ || t - times_.back() > kLate)
			same_since_ = t;
		print_ = print;
		times_.push_back(t);
		if (times_.size() > kTimes)
			times_.pop_front();
		values_.clear();
		if (view.values.size() <= kMostValues)
			values_ = view.values;
		if (!values_.empty())
			past_.push_back({t, values_});
		while (!past_.empty() && (past_.size() > kMostPast || past_.front().t < t - kPast))
			past_.pop_front();
	}

	const std::vector<std::string> &ValueNames(const std::string &code) {
		static const std::map<std::string, std::vector<std::string>> names{
		    {"V_GEO", {"lat", "lon", "alt_amsl"}},
		    {"V_POS3", {"x", "y", "z"}},
		    {"V_VEL3", {"vx", "vy", "vz"}},
		    {"V_ATT", {"roll", "pitch", "yaw"}},
		    {"V_RATE", {"p", "q", "r"}},
		    {"V_ACC", {"ax", "ay", "az"}},
		    {"V_BARO", {"alt_amsl"}},
		    {"V_MAG", {"heading"}},
		    {"V_RNG", {"range"}},
		    {"V_BAT", {"voltage", "remaining", "energy_wh"}},
		    {"V_PEER", {"robot", "x", "y", "z", "vx", "vy", "vz", "battery"}},
		    {"V_REL3", {"robot", "dx", "dy", "dz"}},
		    {"V_DET", {"x", "y", "z", "confidence"}},
		    {"V_PAY", {"package"}},
		    {"V_TAG", {"package", "x", "y", "z", "area", "mass"}},
		    {"V_SLG", {"load", "length", "open"}},
		    {"V_FLD", {"value"}},
		    {"V_P2", {"x", "y", "yaw"}},
		};
		static const std::vector<std::string> none;
		const auto found = names.find(code);
		return found == names.end() ? none : found->second;
	}

	std::optional<double> ViewRecord::Rate() const {
		const std::optional<double> gap = UsualGap(times_);
		// Views come in time with the ticks, so the usual gap alone would be too coarse.
		if (!gap)
			return std::nullopt;
		double sum = 0;
		int count = 0;
		for (std::size_t i = 1; i < times_.size(); ++i)
			if (const double time = times_[i] - times_[i - 1]; time <= kUneven * *gap)
				sum += time, ++count;
		return count / sum;
	}

	bool ViewRecord::Late(double t) const {
		const std::optional<double> gap = UsualGap(times_);
		return gap && t - Last() > std::max(kLate, kLateGaps * *gap);
	}

	std::optional<double> ViewRecord::StuckSince(double t) const {
		return print_ && Last() - same_since_ >= kStuck && t >= same_since_ ? std::optional<double>(same_since_) : std::nullopt;
	}

	void FieldRecord::Update(const MRS::Environment::Worldview &world, double t) {
		const auto note = [t](std::deque<Change> &changes, const std::optional<Value> &value) {
			if (changes.empty() ? !value : changes.back().value == value)
				return;
			changes.push_back({t, value});
			if (changes.size() > kMostChanges)
				changes.pop_front();
		};
		for (const std::string &path : world.PathsWithPrefix("")) {
			const auto entry = world.Raw(path);
			if (!entry || std::holds_alternative<double>(entry->value))
				continue;
			note(changes_[path], world.IsFresh(path, t) ? std::optional<Value>(entry->value) : std::nullopt);
		}
		for (auto &[path, changes] : changes_)
			if (!world.Raw(path))
				note(changes, std::nullopt);
	}

	const std::deque<FieldRecord::Change> *FieldRecord::Changes(const std::string &path) const {
		const auto found = changes_.find(path);
		return found == changes_.end() || found->second.empty() ? nullptr : &found->second;
	}

	std::pair<int, double> FieldRecord::TrueBetween(const std::string &path, double from, double to) const {
		std::pair<int, double> result{0, 0};
		const std::deque<Change> *changes = Changes(path);
		if (!changes)
			return result;
		for (std::size_t i = 0; i < changes->size(); ++i) {
			const Change &change = (*changes)[i];
			const double end = i + 1 < changes->size() ? (*changes)[i + 1].t : to;
			if (change.value != Value(true) || end <= from || change.t >= to)
				continue;
			++result.first;
			result.second += std::min(end, to) - std::max(change.t, from);
		}
		return result;
	}
} // namespace bb
