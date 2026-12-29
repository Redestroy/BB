#include "Interpret.h"

#include <algorithm>
#include <nlohmann/json.hpp>
#include <ostream>
#include <stdexcept>

#include "bb/Text.h"

namespace bb::llm {
	namespace {
		using Json = nlohmann::json;

		// One field of a line in the answer to the agent.
		std::string Field(const std::string &text) {
			std::string field = CleanLine(text);
			std::replace(field.begin(), field.end(), '\t', ' ');
			return field;
		}

		// Tried out with software/llm/trial, which has the same text; change both.
		constexpr const char *kTask =
		    "You turn what a person says to the robot BB into BB commands. Reply with JSON only.\n"
		    "kind \"commands\": the person wants something the commands below can do. List them in order, at most 5.\n"
		    "kind \"question\": a general question that no command answers.\n"
		    "kind \"unclear\": BB has no command for it, or you cannot tell what is meant. Never pick a command that only seems "
		    "close.\n"
		    "\"commands\" is empty unless kind is \"commands\". \"args\" holds only the arguments, as separate texts; leave out "
		    "optional ones that were not asked for.\n";
	} // namespace

	Prompt MakePrompt(const Request &request, bool with_private) {
		std::string system = std::string(kTask) + "\nCommands:\n";
		Json names = Json::array();
		for (const CommandInfo &command : request.commands) {
			system += command.name + (command.usage.empty() ? "" : " " + command.usage) + ": " + command.help + "\n";
			names.push_back(command.name);
		}
		std::string valid;
		for (const Names &list : request.names) {
			if (list.is_private && !with_private)
				continue;
			valid += list.kind + ": ";
			for (std::size_t i = 0; i < list.names.size(); ++i)
				valid += (i ? ", " : "") + list.names[i];
			valid += "\n";
		}
		if (!valid.empty())
			system += "\nValid names:\n" + valid;

		const Json command = {
		    {"type", "object"},
		    {"properties",
		     {{"name", {{"type", "string"}, {"enum", names}}}, {"args", {{"type", "array"}, {"items", {{"type", "string"}}}}}}},
		    {"required", {"name", "args"}},
		    {"additionalProperties", false}};
		const Json schema = {{"type", "object"},
		                     {"properties",
		                      {{"kind", {{"type", "string"}, {"enum", {"commands", "question", "unclear"}}}},
		                       {"commands", {{"type", "array"}, {"items", command}}}}},
		                     {"required", {"kind", "commands"}},
		                     {"additionalProperties", false}};
		return {system, request.text, schema.dump(-1, ' ', false, Json::error_handler_t::replace)};
	}

	std::string ReadAnswer(const Request &request, const std::string &json) {
		const std::runtime_error unusable("its answer was not usable");
		const Json answer = Json::parse(json, nullptr, false);
		try {
			const std::string kind = answer.at("kind").get<std::string>();
			if (kind == "question" || kind == "unclear")
				return "kind\t" + kind + "\n";
			const Json &commands = answer.at("commands");
			if (kind != "commands" || !commands.is_array() || commands.empty() || commands.size() > kMaxCommands)
				throw unusable;
			std::string lines = "kind\tcommands\n";
			for (const Json &command : commands) {
				const std::string name = command.at("name").get<std::string>();
				if (std::none_of(request.commands.begin(), request.commands.end(),
				                 [&](const CommandInfo &known) { return known.name == name; }))
					throw unusable;
				std::vector<std::string> args;
				for (const Json &arg : command.at("args"))
					if (const std::string text = arg.get<std::string>(); !text.empty())
						args.push_back(text);
				lines += "run\t" + Field(name + (args.empty() ? "" : " " + JoinWords(args))) + "\n";
			}
			return lines;
		} catch (const Json::exception &) {
			throw unusable;
		}
	}

	bool Interpret(const Request &request, std::ostream &out) {
		for (const BackendInfo &backend : request.backends) {
			try {
				const Answer answer = Ask(backend, MakePrompt(request, backend.is_private));
				const std::string lines = ReadAnswer(request, answer.text);
				out << "used\t" << Field(backend.name) << "\t" << Field(backend.model) << "\t" << answer.tokens_in << "\t"
				    << answer.tokens_out << "\n"
				    << lines;
				return true;
			} catch (const std::exception &e) {
				out << "failed\t" << Field(backend.name) << "\t" << Field(e.what()) << "\n";
			}
		}
		return false;
	}
} // namespace bb::llm
