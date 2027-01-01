#pragma once
// `warn`: conditions on world fields that BB checks until someone stops it, and tools that it runs for them all the time.
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <mrs/task/Condition.h>

#include "Tool.h"
#include "bb/Agent.h"
#include "bb/Camera.h"

namespace bb {
	// An MRS condition from the words of a person: FIELD, `not FIELD`, or FIELD <, <=, =, !=, >= or > NUMBER, joined by `and` or
	// by `or`. Throws std::runtime_error.
	MRS::Task::ConditionPtr ReadCondition(const std::string &text);

	// The fields in such a condition, each with what it has to be.
	std::vector<FieldWatch> FieldsIn(const std::string &condition, const std::string &name);

	struct WatchSettings {
		std::string condition; // for ReadCondition
		std::string text;      // the warning, or empty for the condition itself
		std::string tool;      // that runs for it, or empty
		std::string camera;    // whose pictures the tool gets, or empty for the main one
		double every = 5;      // s from one start of the tool to the next
	};
	using WatchList = std::map<std::string, WatchSettings>; // by name

	// The numbers that tools find, on their way into the world fields. A line such as "faces: 2" becomes seen.CAMERA.faces, and
	// for the main camera also seen.faces.
	struct Finding {
		std::string path; // without "seen."
		double value = 0;
		double stamp = 0, max_age = 0; // s
	};
	using Findings = std::deque<Finding>;

	// Writes them. A view processor, so that MRS knows where these fields come from and tasks can use them.
	class FindingsProcessor : public MRS::Environment::IViewProcessor {
	  public:
		explicit FindingsProcessor(std::shared_ptr<Findings> findings) : findings_(std::move(findings)) {}
		std::string Name() const override { return "Findings"; }
		std::vector<std::string> Subscriptions() const override { return {kImageView}; }
		std::vector<std::string> Provides() const override { return {"seen"}; }
		void Process(const MRS::Environment::View &, MRS::Environment::Worldview &, double) override {}
		void Tick(MRS::Environment::Worldview &world, double) override;

	  private:
		std::shared_ptr<Findings> findings_;
	};

	class Watch {
	  public:
		// Throws std::runtime_error for a wrong condition.
		Watch(std::string name, WatchSettings settings, std::optional<ToolSettings> tool);

		// Whether to warn now. That is once each time the condition becomes true, but not again within kPause. A condition that
		// is not known, as without pictures, changes nothing.
		bool Check(const MRS::Environment::Worldview &world, double t);

		// Runs the tool when it is time. `newest` gives the picture for it, or null; `main` is the name of the main camera.
		void RunTool(double t, const std::string &folder, const std::string &main, const PictureStore &pictures,
		             Findings &findings);

		const std::string &Condition() const { return settings_.condition; }
		const std::string &Name() const { return name_; }
		const std::string &Text() const { return settings_.text.empty() ? settings_.condition : settings_.text; }
		// For people: the condition, whether it is true now, and how often it warned.
		std::string Describe(const MRS::Environment::Worldview &world, double t) const;

	  private:
		MRS::Task::Truth Now(const MRS::Environment::Worldview &world, double t) const;

		static constexpr double kPause = 10; // s
		std::string name_;
		WatchSettings settings_;
		std::optional<ToolSettings> tool_;
		MRS::Task::ConditionPtr condition_;
		bool warned_ = false;
		int count_ = 0;
		double last_ = 0; // s, the last warning
		std::unique_ptr<Job> job_;
		double next_ = 0;     // s, when the tool starts again
		std::string problem_; // why the tool found nothing
	};
} // namespace bb
