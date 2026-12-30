#include "Helper.h"

#include <algorithm>
#include <cstdlib>
#include <locale>
#include <sstream>
#include <unistd.h>

#include "bb/Process.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		// bb-llm, next to the program that runs. $BB_LLM is for the tests.
		std::string Helper() {
			if (const char *program = std::getenv("BB_LLM"); program && *program)
				return program;
			char path[4096];
			const ssize_t n = readlink("/proc/self/exe", path, sizeof path);
			const std::string self(path, n > 0 ? static_cast<std::size_t>(n) : 0);
			return self.substr(0, self.rfind('/') + 1) + "bb-llm";
		}

		std::vector<std::string> Fields(const std::string &line) {
			std::vector<std::string> fields(1);
			for (const char c : line)
				if (c == '\t')
					fields.emplace_back();
				else
					fields.back() += c;
			return fields;
		}
	} // namespace

	std::string Field(const std::string &text) {
		std::string field = CleanLine(text);
		std::replace(field.begin(), field.end(), '\t', ' ');
		return field;
	}

	std::string BackendLines(const Backends &backends, const Route &route, const llm::Limits &limits) {
		std::ostringstream lines;
		lines.imbue(std::locale::classic());
		for (const std::string &name : route) {
			const LlmBackend &backend = backends.at(name);
			const llm::Price price = backend.price.value_or(llm::Price{});
			lines << "backend\t" << Field(name) << "\t" << (backend.claude ? "claude" : "openai") << "\t" << Field(backend.url)
			      << "\t" << Field(backend.model) << "\t" << Field(backend.effort) << "\t" << backend.timeout << "\t"
			      << (backend.is_private ? "private" : "cloud") << "\t" << Field(backend.key_file) << "\t" << price.in << "\t"
			      << price.out << "\n";
		}
		lines << "limits\t" << limits.day << "\t" << limits.month << "\t" << limits.minute << "\n";
		return lines.str();
	}

	std::unique_ptr<Job> StartHelper(const Backends &backends, const Route &route, const std::string &request) {
		double timeout = 5;
		for (const std::string &name : route)
			timeout += backends.at(name).timeout + 5;
		return StartProcess({{Helper()}, "", timeout, request});
	}

	void Reply::Take(const std::string &line) {
		const std::vector<std::string> fields = Fields(line);
		if (fields[0] == "failed" && fields.size() == 3)
			failed += (failed.empty() ? "" : "; ") + fields[1] + ": " + fields[2];
		else if (fields[0] == "kind" && fields.size() == 2)
			kind = fields[1];
		else if ((fields[0] == "run" || fields[0] == "answer" || fields[0] == "heard") && fields.size() == 2)
			lines.push_back(fields[1]);
		else if (fields[0] == "used" && fields.size() == 5)
			used = fields[1];
		else if (other.empty())
			other = line;
	}

	Result Reply::Problem(const Result &ended, const std::string &who) const {
		return Result::Error(!failed.empty() ? "no " + who + " answered: " + failed
		                                     : "bb-llm failed: " + (other.empty() ? ended.message : other));
	}
} // namespace bb
