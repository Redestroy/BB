#include "Backend.h"

#include <algorithm>
#include <chrono>
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace bb::llm {
	namespace {
		using Json = nlohmann::json;
		constexpr int kCheckTime = 1;                   // s; a computer that is off does not answer at all
		constexpr int kConnectTime = 2;                 // s
		constexpr std::size_t kMaxAnswer = 1024 * 1024; // bytes

		// What the server says went wrong, or its status.
		std::string Problem(const httplib::Response &response) {
			std::string message;
			const Json body = Json::parse(response.body, nullptr, false);
			if (body.is_object() && body.contains("error")) {
				const Json &error = body["error"];
				if (error.is_string())
					message = error.get<std::string>();
				else if (error.is_object() && error.contains("message") && error["message"].is_string())
					message = error["message"].get<std::string>();
			}
			return "HTTP status " + std::to_string(response.status) + (message.empty() ? "" : ": " + message.substr(0, 200));
		}
		// Whether a server of your own answers and has the model. It may be off while its computer is on, or the other way
		// round, so only its answer counts. This request loads no model, so it takes no graphics memory from a game.
		void CheckReachable(httplib::Client &client, const std::string &path, const std::string &model) {
			client.set_connection_timeout(kCheckTime);
			client.set_max_timeout(std::chrono::seconds(kCheckTime));
			const auto response = client.Get(path + "/models");
			if (!response)
				throw std::runtime_error("not reachable");
			if (response->status != 200)
				throw std::runtime_error(Problem(*response));
			const Json list = Json::parse(response->body, nullptr, false);
			if (!list.is_object() || !list.contains("data") || !list["data"].is_array())
				throw std::runtime_error("not an answer that BB understands");
			for (const Json &entry : list["data"])
				if (entry.is_object() && entry.contains("id") && (entry["id"] == model || entry["id"] == model + ":latest"))
					return;
			throw std::runtime_error("it does not have the model " + model);
		}
	} // namespace

	Answer Ask(const BackendInfo &backend, const Prompt &prompt) {
		const std::size_t host = backend.url.find("://");
		if (host == std::string::npos)
			throw std::runtime_error("no address");
		const std::size_t slash = std::min(backend.url.find('/', host + 3), backend.url.size());
		std::string path = backend.url.substr(slash);
		while (!path.empty() && path.back() == '/')
			path.pop_back();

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

		httplib::Client client(backend.url.substr(0, slash));
		if (!client.is_valid())
			throw std::runtime_error("cannot use the address");
		client.set_payload_max_length(kMaxAnswer);
		client.set_follow_location(false);
		if (backend.is_private)
			CheckReachable(client, path, backend.model);
		client.set_connection_timeout(kConnectTime);
		client.set_read_timeout(backend.timeout);
		client.set_max_timeout(std::chrono::seconds(backend.timeout));
		const auto response = client.Post(path + "/chat/completions", body.dump(-1, ' ', false, Json::error_handler_t::replace),
		                                  "application/json");
		if (!response) {
			const httplib::Error error = response.error();
			throw std::runtime_error(
			    error == httplib::Error::Connection || error == httplib::Error::ConnectionTimeout ? "not reachable"
			    : error == httplib::Error::Read || error == httplib::Error::Timeout               ? "no answer in time"
			                                                                                      : httplib::to_string(error));
		}
		if (response->status != 200)
			throw std::runtime_error(Problem(*response));

		const Json reply = Json::parse(response->body, nullptr, false);
		try {
			const Json &choice = reply.at("choices").at(0);
			if (choice.value("finish_reason", "") == "length")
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
