#pragma once
// What MRS does not keep: how regularly each sensor gives views, and what fields without a number were before. This knows
// only MRS and nothing about BB, so that it can move there.
#include <cstddef>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <mrs/world/View.h>
#include <mrs/world/Worldview.h>

namespace bb {
	// The views of one sensor with one code.
	class ViewRecord {
	  public:
		// `print` is the same for views with the same content. Leave it out for views that may well be the same, such as a
		// temperature: only the others can be stuck.
		void Add(const MRS::Environment::View &view, double t, std::optional<std::size_t> print);

		double Last() const { return times_.back(); } // s, when the newest view came
		// Views a second, or nothing when there are too few or they come at no regular times.
		std::optional<double> Rate() const;
		// They came regularly and have stopped.
		bool Late(double t) const;
		// Since when all views are the same, if that is so for long.
		std::optional<double> StuckSince(double t) const;
		// The numbers of the newest view, when there are only a few.
		const std::vector<double> &Values() const { return values_; }
		// Those of the last minute, the oldest first.
		struct Sample {
			double t = 0;
			std::vector<double> values;
		};
		const std::deque<Sample> &Past() const { return past_; }

	  private:
		std::deque<double> times_;
		std::optional<std::size_t> print_;
		double same_since_ = 0;
		std::vector<double> values_;
		std::deque<Sample> past_;
	};

	// What the numbers of a view are, from the table of views in the specification of MRS. Empty for a code that is not in it.
	const std::vector<std::string> &ValueNames(const std::string &code);

	// By the source and the code of the views.
	using ViewRecords = std::map<std::pair<std::string, std::string>, ViewRecord>;

	// The changes of the fields that are true or false, or a word. MRS keeps the numbers itself.
	class FieldRecord {
	  public:
		using Value = MRS::Environment::FieldValue;
		struct Change {
			double t = 0;
			std::optional<Value> value; // empty from when it is not known
		};
		void Update(const MRS::Environment::Worldview &world, double t);
		void Clear() { changes_.clear(); }
		// The oldest first. Null for a field that was never written, or has numbers.
		const std::deque<Change> *Changes(const std::string &path) const;
		// How often a field became true between two times, and for how many seconds it was.
		std::pair<int, double> TrueBetween(const std::string &path, double from, double to) const;

	  private:
		std::map<std::string, std::deque<Change>> changes_;
	};
} // namespace bb
