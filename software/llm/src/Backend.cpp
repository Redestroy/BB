#include "Backend.h"

#include <nlohmann/json.hpp>
#include <stdexcept>

#include "Http.h"

namespace bb::llm {
	namespace {
		using Json =
		    nlohmann::ordered_json;   // models write the fields in the order of the schema, and should decide on the kind first
		constexpr int kCheckTime = 1; // s; a computer that is off does not answer at all

		// The answer as JSON. Throws with what the server says went wrong, or its status.
		Json Read(const HttpAnswer &answer) {
			const Json body = Json::parse(answer.body, nullptr, false);
			if (answer.status == 200) {
				if (!body.is_object())
					throw std::runtime_error("not an answer that BB understands");
				return body;
			}
			std::string message;
			if (body.is_object() && body.contains("error")) {
				const Json &error = body["error"];
				if (error.is_string())
					message = error.get<std::string>();
				else if (error.is_object() && error.contains("message") && error["message"].is_string())
					message = error["message"].get<std::string>();
			}
			throw std::runtime_error("HTTP status " + std::to_string(answer.status) +
			                         (message.empty() ? "" : ": " + message.substr(0, 200)));
		}

		// Whether a server of your own answers and has the model. It may be off while its computer is on, so only its
		// answer counts. This request loads no model, so it takes no graphics memory from a game.
		void CheckReachable(const std::string &url, const std::string &model) {
			HttpAnswer answer;
			try {
				answer = Send({url + "/models", "", kCheckTime, kCheckTime});
			} catch (const std::exception &) {
				throw std::runtime_error("not reachable");
			}
			const Json list = Read(answer);
			if (!list.contains("data") || !list["data"].is_array())
				throw std::runtime_error("not an answer that BB understands");
			for (const Json &entry : list["data"])
				if (entry.is_object() && entry.contains("id") && (entry["id"] == model || entry["id"] == model + ":latest"))
					return;
			throw std::runtime_error("it does not have the model " + model);
		}
	} // namespace

	Answer Ask(const BackendInfo &backend, const Prompt &prompt) {
		std::string url = backend.url;
		while (!url.empty() && url.back() == '/')
			url.pop_back();
		if (backend.is_private)
			CheckReachable(url, backend.model);

		Json body = {
		    {"model", backend.model},
		    {"temperature", 0},
		    {"max_tokens", prompt.max_tokens},
		    {"messages", {{{"role", "system"}, {"content", prompt.system}}, {{"role", "user"}, {"content", prompt.text}}}},
		    {"response_format",
		     {{"type", "json_schema"},
		      {"json_schema", {{"name", "bb"}, {"strict", true}, {"schema", Json::parse(prompt.schema)}}}}},
		};
		if (!backend.effort.empty())
			body["reasoning_effort"] = backend.effort;
		HttpRequest request;
		request.url = url + "/chat/completions";
		request.json = body.dump(-1, ' ', false, Json::error_handler_t::replace);
		request.timeout = backend.timeout;
		const Json reply = Read(Send(request));
		try {
			const Json &choice = reply.at("choices").at(0);
			if (choice.contains("finish_reason") && choice["finish_reason"] == "length")
				throw std::runtime_error("the answer was too long");
			Answer answer{choice.at("message").at("content").get<std::string>()};
			if (reply.contains("usage") && reply["usage"].is_object()) {
				answer.tokens_in = reply["usage"].value("prompt_tokens", 0L);
				answer.tokens_out = reply["usage"].value("completion_tokens", 0L);
			}
			return answer;
		} catch (const Json::exception &) {
			throw std::runtime_error("not an answer that BB understands");
		}
	}
} // namespace bb::llm
