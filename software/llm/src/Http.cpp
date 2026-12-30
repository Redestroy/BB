#include "Http.h"

#include <algorithm>
#include <chrono>
#include <httplib.h>
#include <stdexcept>

namespace bb::llm {
	namespace {
		constexpr std::size_t kMaxAnswer = 1024 * 1024; // bytes
	}

	HttpAnswer Send(const HttpRequest &request) {
		const std::size_t scheme = request.url.find("://");
		if (scheme == std::string::npos)
			throw std::runtime_error("no address");
		const std::size_t slash = std::min(request.url.find('/', scheme + 3), request.url.size());
		const std::string path = request.url.substr(slash);

		httplib::Client client(request.url.substr(0, slash));
		if (!client.is_valid())
			throw std::runtime_error("cannot use the address");
		client.set_connection_timeout(request.connect_timeout);
		client.set_read_timeout(request.timeout);
		client.set_max_timeout(std::chrono::seconds(request.timeout));
		client.set_payload_max_length(kMaxAnswer);
		client.set_follow_location(false);
		httplib::Headers headers;
		for (const auto &[name, value] : request.headers)
			headers.emplace(name, value);
		const auto response =
		    request.json.empty() ? client.Get(path, headers) : client.Post(path, headers, request.json, "application/json");
		if (response)
			return {response->status, response->body};
		switch (response.error()) {
		case httplib::Error::Connection:
		case httplib::Error::ConnectionTimeout:
			throw NotSent("not reachable");
		case httplib::Error::SSLConnection:
		case httplib::Error::SSLLoadingCerts:
		case httplib::Error::SSLServerVerification:
		case httplib::Error::SSLServerHostnameVerification:
			throw NotSent("its certificate cannot be checked (" + httplib::to_string(response.error()) + ")");
		case httplib::Error::Read:
		case httplib::Error::Timeout:
			throw std::runtime_error("no answer in time");
		default:
			throw std::runtime_error(httplib::to_string(response.error()));
		}
	}
} // namespace bb::llm
