#include "Backend.h"

#include <algorithm>
#include <nlohmann/json.hpp>
#include <stdexcept>

#include "Http.h"
#include "bb/KeyFile.h"

namespace bb::llm {
	namespace {
		using Json = nlohmann::ordered_json; // models write the fields in the order of the schema
		constexpr int kCheckTime = 1;        // s; a computer that is off does not answer at all

		// The answer as JSON. Throws with what the server says went wrong, or its status.
		Json Read(const HttpAnswer &answer) {
			const Json body = Json::parse(answer.body, nullptr, false);
			if (answer.status == 200) {
				if (!body.is_object())
					throw std::runtime_error("not an answer that BB understands");
				return body;
			}
			std::string message;
			const Json &whole = body.is_array() && !body.empty() ? body[0] : body; // Gemini has a list around it
			if (whole.is_object() && whole.contains("error")) {
				const Json &error = whole["error"];
				if (error.is_string())
					message = error.get<std::string>();
				else if (error.is_object() && error.contains("message") && error["message"].is_string())
					message = error["message"].get<std::string>();
			}
			message = "HTTP status " + std::to_string(answer.status) + (message.empty() ? "" : ": " + message.substr(0, 200));
			if (answer.status >= 400 && answer.status < 500)
				throw NotSent(message);
			throw std::runtime_error(message);
		}

		std::string Url(const BackendInfo &backend, const std::string &path) {
			return backend.url.substr(0, backend.url.find_last_not_of('/') + 1) + path;
		}

		std::string Text(const Json &json) {
			return json.dump(-1, ' ', false, Json::error_handler_t::replace);
		}

		std::string OpenAiBody(const BackendInfo &backend, const Prompt &prompt) {
			Json body = {
			    {"model", backend.model},
			    {"temperature", 0},
			    {"max_tokens", prompt.max_tokens},
			    {"messages", {{{"role", "system"}, {"content", prompt.system}}, {{"role", "user"}, {"content", prompt.text}}}},
			};
			if (!prompt.schema.empty())
				body["response_format"] = {
				    {"type", "json_schema"},
				    {"json_schema", {{"name", "bb"}, {"strict", true}, {"schema", Json::parse(prompt.schema)}}}};
			if (!backend.effort.empty())
				body["reasoning_effort"] = backend.effort;
			return Text(body);
		}

		// Claude's own interface. It takes no temperature.
		std::string ClaudeBody(const BackendInfo &backend, const Prompt &prompt) {
			Json output = Json::object();
			if (!prompt.schema.empty())
				output["format"] = {{"type", "json_schema"}, {"schema", Json::parse(prompt.schema)}};
			if (!backend.effort.empty() && backend.effort != "none")
				output["effort"] = backend.effort;
			Json body = {{"model", backend.model},
			             {"max_tokens", prompt.max_tokens},
			             {"system", prompt.system},
			             {"messages", Json::array({{{"role", "user"}, {"content", prompt.text}}})}};
			if (!output.empty())
				body["output_config"] = output;
			if (backend.effort == "none")
				body["thinking"] = {{"type", "disabled"}};
			return Text(body);
		}

		Answer ReadOpenAi(const Json &reply) {
			Answer answer;
			if (reply.contains("usage") && reply["usage"].is_object()) {
				const Json &usage = reply["usage"];
				answer.tokens_in = usage.value("prompt_tokens", 0L);
				// What a model thinks costs too, but not every service counts it as part of the completion.
				answer.tokens_out =
				    std::max(usage.value("completion_tokens", 0L), usage.value("total_tokens", 0L) - answer.tokens_in);
			}
			const Json &choice = reply.at("choices").at(0);
			answer.cut = choice.contains("finish_reason") && choice["finish_reason"] == "length";
			if (const Json &message = choice.at("message"); message.contains("content") && message["content"].is_string())
				answer.text = message["content"].get<std::string>();
			else
				answer.problem = "it declined to answer";
			return answer;
		}

		Answer ReadClaude(const Json &reply) {
			Answer answer;
			if (reply.contains("usage") && reply["usage"].is_object()) {
				answer.tokens_in = reply["usage"].value("input_tokens", 0L);
				answer.tokens_out = reply["usage"].value("output_tokens", 0L);
			}
			const std::string reason = reply.at("stop_reason").get<std::string>();
			answer.cut = reason == "max_tokens";
			if (!answer.cut && reason != "end_turn")
				answer.problem = "it declined to answer (" + reason + ")";
			for (const Json &block : reply.at("content")) // thinking can come before the text
				if (block.at("type") == "text")
					answer.text += block.at("text").get<std::string>();
			return answer;
		}
	} // namespace

	// It may be off while its computer is on, so only its answer counts. This request loads no model, so it takes no graphics
	// memory from a game.
	void CheckReachable(const BackendInfo &backend) {
		HttpRequest request;
		request.url = Url(backend, "/models");
		request.connect_timeout = request.timeout = kCheckTime;
		if (!backend.key_file.empty())
			request.headers = ReadKeyFile(backend.key_file);
		HttpAnswer answer;
		try {
			answer = Send(request);
		} catch (const std::exception &) {
			throw std::runtime_error("not reachable");
		}
		const Json list = Read(answer);
		if (!list.contains("data") || !list["data"].is_array())
			throw std::runtime_error("not an answer that BB understands");
		for (const Json &entry : list["data"])
			if (entry.is_object() && entry.contains("id") &&
			    (entry["id"] == backend.model || entry["id"] == backend.model + ":latest"))
				return;
		throw std::runtime_error("it does not have the model " + backend.model);
	}

	Answer Ask(const BackendInfo &backend, const Prompt &prompt) {
		HttpRequest request;
		request.timeout = backend.timeout;
		if (!backend.key_file.empty()) {
			try {
				request.headers = ReadKeyFile(backend.key_file);
			} catch (const std::exception &e) {
				throw NotSent(e.what());
			}
		}
		if (backend.claude) {
			request.url = Url(backend, "/messages");
			request.json = ClaudeBody(backend, prompt);
			request.headers.emplace_back("anthropic-version", "2026-10-21");
		} else {
			request.url = Url(backend, "/chat/completions");
			request.json = OpenAiBody(backend, prompt);
		}
		const Json reply = Read(Send(request));
		try {
			return backend.claude ? ReadClaude(reply) : ReadOpenAi(reply);
		} catch (const Json::exception &) {
			throw std::runtime_error("not an answer that BB understands");
		}
	}

	std::int64_t MostTokensIn(const Prompt &prompt) {
		// No token is shorter than a byte. The rest is for what a service adds around the texts.
		return static_cast<std::int64_t>(prompt.system.size() + prompt.text.size() + prompt.schema.size() + 500);
	}
} // namespace bb::llm
