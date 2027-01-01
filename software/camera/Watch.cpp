#include "Watch.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

#include "bb/ConfigFile.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		using MRS::Task::ConditionPtr;
		using MRS::Task::LogicalOperation;
		using MRS::Task::Truth;

		const std::map<std::string, std::string> kOperators{{"<", "lt"},  {"<=", "le"}, {"=", "eq"}, {"==", "eq"},
		                                                    {"!=", "ne"}, {">=", "ge"}, {">", "gt"}};

		bool IsField(const std::string &word) {
			return !word.empty() && word != "not" && std::isalpha(static_cast<unsigned char>(word[0])) && word.back() != '.' &&
			       word.find("..") == std::string::npos &&
			       std::all_of(word.begin(), word.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '.'; });
		}

		// The words, also where nobody typed a space: "camera.light<10".
		std::vector<std::string> ConditionWords(const std::string &text) {
			std::vector<std::string> words;
			char kind = ' '; // of the last character: a space, an operator, or anything else
			for (const char c : text) {
				const char now = std::isspace(static_cast<unsigned char>(c))        ? ' '
				                 : std::string("<>=!").find(c) == std::string::npos ? 'a'
				                                                                    : '<';
				if (now != ' ') {
					if (now != kind)
						words.emplace_back();
					words.back() += c;
				}
				kind = now;
			}
			return words;
		}

		ConditionPtr ReadPart(const std::vector<std::string> &words) {
			if (words.size() == 1 && IsField(words[0]))
				return std::make_unique<MRS::Task::PredicateCondition>(words[0], true);
			if (words.size() == 2 && words[0] == "not" && IsField(words[1]))
				return std::make_unique<MRS::Task::PredicateCondition>(words[1], false);
			if (words.size() == 3 && IsField(words[0]) && kOperators.count(words[1]))
				return std::make_unique<MRS::Task::ParameterCondition>(words[0], kOperators.at(words[1]),
				                                                       ReadNumber(words[2], -1e9, 1e9), 1e-6);
			throw std::runtime_error("a condition is a world field such as camera.motion, 'not FIELD', or a comparison such as "
			                         "camera.light < 10, with 'and' or 'or' between them");
		}
	} // namespace

	ConditionPtr ReadCondition(const std::string &text) {
		std::vector<ConditionPtr> parts;
		std::vector<std::string> part;
		std::string joint;
		for (const std::string &word : ConditionWords(text)) {
			if (word != "and" && word != "or") {
				part.push_back(word);
				continue;
			}
			if (!joint.empty() && word != joint)
				throw std::runtime_error("a condition has only 'and' or only 'or' in it");
			joint = word;
			parts.push_back(ReadPart(part));
			part.clear();
		}
		parts.push_back(ReadPart(part));
		if (parts.size() == 1)
			return std::move(parts[0]);
		return std::make_unique<MRS::Task::LogicCondition>(joint == "and" ? LogicalOperation::AND : LogicalOperation::OR,
		                                                   std::move(parts));
	}

	std::vector<FieldWatch> FieldsIn(const std::string &condition, const std::string &name) {
		std::vector<FieldWatch> fields;
		const std::vector<std::string> words = ConditionWords(condition);
		for (std::size_t i = 0; i < words.size(); ++i) {
			if (words[i] == "and" || words[i] == "or")
				continue;
			FieldWatch field{words[i], "", {}, name};
			if (words[i] == "not" && i + 1 < words.size())
				field = {words[++i], "no", {}, name};
			else if (i + 2 < words.size() && kOperators.count(words[i + 1])) {
				field.condition = words[i + 1] + " " + words[i + 2];
				field.limit = ReadNumber(words[i + 2], -1e9, 1e9);
				i += 2;
			}
			fields.push_back(std::move(field));
		}
		return fields;
	}

	void FindingsProcessor::Tick(MRS::Environment::Worldview &world, double) {
		for (const Finding &finding : *findings_) {
			world.SetMaxAge("seen." + finding.path, finding.max_age);
			world.SetScalar("seen." + finding.path, finding.value, finding.stamp, Name());
		}
		findings_->clear();
	}

	Watch::Watch(std::string name, WatchSettings settings, std::optional<ToolSettings> tool)
	    : name_(std::move(name)), settings_(std::move(settings)), tool_(std::move(tool)),
	      condition_(ReadCondition(settings_.condition)) {}

	Truth Watch::Now(const MRS::Environment::Worldview &world, double t) const {
		return condition_->Evaluate({world, t, 0, nullptr, {}});
	}

	bool Watch::Check(const MRS::Environment::Worldview &world, double t) {
		const Truth now = Now(world, t);
		if (now == Truth::False)
			warned_ = false;
		if (now != Truth::True || warned_ || (count_ && t - last_ < kPause))
			return false;
		warned_ = true;
		last_ = t;
		++count_;
		return true;
	}

	void Watch::RunTool(double t, const std::string &folder, const std::string &main, const PictureStore &pictures,
	                    Findings &findings) {
		if (!tool_)
			return;
		if (job_) {
			std::optional<Result> result;
			try {
				result = job_->Poll([](const std::string &) {});
			} catch (const std::exception &e) {
				result = Result::Error(e.what());
			}
			if (result) {
				problem_ = result->ok ? "" : result->message;
				job_.reset();
			}
			return;
		}
		if (t < next_)
			return;
		const std::string camera = settings_.camera.empty() ? main : settings_.camera;
		const PictureStore::Pointer picture = pictures.Newest(camera);
		if (!picture || t - picture->time > settings_.every + 3) {
			problem_ = "no new picture from " + camera;
			return;
		}
		next_ = t + settings_.every;
		// What it finds holds until it had the time to look twice again.
		const auto done = [&findings, camera, is_main = camera == main, stamp = picture->time,
		                   age = 2 * settings_.every + tool_->timeout](const std::string &text, const PictureStore::Pointer &) {
			for (const std::string &line : CleanLines(text)) {
				const std::size_t colon = line.find(": ");
				if (colon == std::string::npos || !IsField(line.substr(0, colon)))
					continue;
				double value = 0;
				try {
					value = ReadNumber(line.substr(colon + 2), -1e12, 1e12);
				} catch (const std::exception &) { // a line for people
					continue;
				}
				const std::string field = line.substr(0, colon);
				findings.push_back({camera + "." + field, value, stamp, age});
				if (is_main)
					findings.push_back({field, value, stamp, age});
			}
			return Result::Ok();
		};
		try {
			job_ = bb::RunTool(settings_.tool, *tool_, folder, {"jpg", picture->data}, done);
		} catch (const std::exception &e) {
			problem_ = e.what();
		}
	}

	std::string Watch::Describe(const MRS::Environment::Worldview &world, double t) const {
		const Truth now = Now(world, t);
		std::string text = name_ == settings_.condition ? name_ : name_ + "  " + settings_.condition;
		text += now == Truth::True ? ", true now" : now == Truth::False ? ", not now" : ", not known now";
		if (count_)
			text += ", warned " + std::to_string(count_) + (count_ == 1 ? " time" : " times") + ", last " +
			        std::to_string(static_cast<long>(t - last_)) + " s ago";
		return text + (problem_.empty() ? "" : "; " + settings_.tool + ": " + problem_);
	}
} // namespace bb
