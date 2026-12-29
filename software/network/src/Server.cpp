#include "Server.h"

#include <algorithm>
#include <cstdio>
#include <poll.h>
#include <stdexcept>

#include <httplib.h>

#include "Json.h"
#include "bb/Client.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		constexpr std::size_t kThreads = 20;
		constexpr int kMaxRunning = 8;                      // commands at a time; the agent has 16 connections for everyone
		constexpr std::size_t kMaxOutput = 4 * 1024 * 1024; // bytes that a command may print
		constexpr int kMaxFailures = 10;                    // wrong keys from an address in a minute
		constexpr std::chrono::minutes kUploadTime{10};     // for one file
		const std::string kAssets = "/v1/assets";
		constexpr const char *kJson = "application/json";

		void Refuse(httplib::Response &out, int status, const std::string &message) {
			out.status = status;
			out.set_content(JsonResult(Result::Error(message)), kJson);
		}

		void Log(const httplib::Request &in, const std::string &text) {
			std::fprintf(stderr, "bb-network: %s %s\n", in.remote_addr.c_str(), CleanLine(text).c_str());
		}
	} // namespace

	ApiServer::ApiServer(KeyStore keys, const ServerCertificate &c, int port, std::string agent, std::string assets,
	                     std::chrono::milliseconds limit)
	    : keys_(std::move(keys)), agent_(std::move(agent)), assets_(std::move(assets)), connections_(limit) {
		httplib::SSLServer::PemMemory pem{};
		pem.cert_pem = c.certificate.c_str();
		pem.cert_pem_len = c.certificate.size();
		pem.key_pem = c.key.c_str();
		pem.key_pem_len = c.key.size();
		server_ = std::make_unique<httplib::SSLServer>(pem);
		if (!server_->is_valid())
			throw std::runtime_error("the certificate does not work");
		server_->new_task_queue = [] { return new httplib::ThreadPool(kThreads); };
		// One request on a connection, so that Connections sees every request from its start.
		server_->set_keep_alive_max_count(1);
		server_->set_keep_alive_parking(false);
		server_->set_read_timeout(5);
		server_->set_write_timeout(10);
		server_->set_payload_max_length(AssetLimits().file); // commands and tasks have lower limits of their own
		// SO_REUSEADDR alone: with the server's default, SO_REUSEPORT, a second program could share the port.
		server_->set_socket_options([](int socket) {
			const int on = 1;
			setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
		});
		server_->set_accept_handler([this](int socket) { return connections_.Open(socket); });
		Route();
		// IPv4 only: an IPv6 address of a home device can often be reached from the internet.
		if (port == 0)
			port_ = server_->bind_to_any_port("0.0.0.0");
		else if (server_->bind_to_port("0.0.0.0", port))
			port_ = port;
		if (port_ <= 0)
			throw std::runtime_error("cannot open port " + std::to_string(port) + "; is another program using it?");
		thread_ = std::thread([this] { server_->listen_after_bind(); });
		server_->wait_until_ready();
	}

	ApiServer::~ApiServer() {
		stopping_ = true;
		server_->stop();
		thread_.join();
	}

	void ApiServer::SetCertificate(const ServerCertificate &c) {
		if (!server_->update_certs_pem(c.certificate.c_str(), c.key.c_str()))
			throw std::runtime_error("the new certificate does not work");
	}

	void ApiServer::Tick() {
		connections_.Expire();
		const std::lock_guard<std::mutex> lock(failures_mutex_);
		const auto now = std::chrono::steady_clock::now();
		for (auto it = failures_.begin(); it != failures_.end();)
			it = now - it->second.since > std::chrono::minutes(1) ? failures_.erase(it) : std::next(it);
	}

	std::optional<Key> ApiServer::Login(const In &in, Out &out) {
		const std::string header = in.get_header_value("Authorization"), bearer = "Bearer ";
		std::optional<Key> key;
		if (header.compare(0, bearer.size(), bearer) == 0)
			key = keys_.Find(header.substr(bearer.size()));
		if (key)
			return key;
		out.set_header("WWW-Authenticate", "Bearer");
		int count;
		{
			const std::lock_guard<std::mutex> lock(failures_mutex_);
			Failures &failures = failures_[in.remote_addr];
			if (failures.count == 0)
				failures.since = std::chrono::steady_clock::now();
			count = ++failures.count;
		}
		if (count <= kMaxFailures)
			Log(in, "no valid key");
		if (count > kMaxFailures)
			Refuse(out, 429, "too many requests without a valid key; wait a minute");
		else
			Refuse(out, 401, "this needs a valid key: Authorization: Bearer KEY");
		return std::nullopt;
	}

	void ApiServer::Route() {
		// Before the body is read, so that only a device with a key can send one.
		server_->set_pre_routing_handler([this](const In &in, Out &out) {
			const auto refused = [&] {
				connections_.Take(in.remote_addr, in.remote_port);
				return httplib::Server::HandlerResponse::Handled;
			};
			const std::optional<Key> key = Login(in, out);
			if (!key)
				return refused();
			const bool run = in.path == "/v1/run", tasks = in.path == "/v1/tasks", status = in.path == "/v1/status";
			const bool assets = in.path == kAssets, asset = in.path.compare(0, kAssets.size() + 1, kAssets + "/") == 0;
			const bool upload = asset && in.method == "PUT";
			if (!run && !tasks && !status && !assets && !asset)
				Refuse(out, 404, "there is only /v1/run, /v1/tasks, /v1/status and /v1/assets");
			else if (assets || asset) {
				if (!(in.method == "GET" && assets) && !(in.method == "DELETE" && asset) && !upload)
					Refuse(out, 405, "use GET /v1/assets, or PUT or DELETE /v1/assets/PATH");
				else if (key->level != Level::CONTROL)
					Refuse(out, 403, kReadOnly);
				else if (!upload && (in.has_header("Transfer-Encoding") || in.get_header_value_u64("Content-Length") > 0))
					Refuse(out, 400, "this request has no body");
				else
					return httplib::Server::HandlerResponse::Unhandled;
			} else if (!(in.method == "POST" && (run || tasks)) && !(in.method == "PUT" && tasks) &&
			           !(in.method == "GET" && status))
				Refuse(out, 405, "use POST /v1/run, POST or PUT /v1/tasks, or GET /v1/status");
			else if (tasks && key->level != Level::CONTROL)
				Refuse(out, 403, kReadOnly);
			else if (status && (in.has_header("Transfer-Encoding") || in.get_header_value_u64("Content-Length") > 0))
				Refuse(out, 400, "this request has no body");
			else
				return httplib::Server::HandlerResponse::Unhandled;
			return refused();
		});
		server_->set_exception_handler([](const In &, Out &out, std::exception_ptr error) {
			try {
				std::rethrow_exception(error);
			} catch (const ConnectionError &e) {
				Refuse(out, 503, e.what());
			} catch (const AssetError &e) {
				Refuse(out, e.status, e.what());
			} catch (const std::exception &e) {
				std::fprintf(stderr, "bb-network: %s\n", CleanLine(e.what()).c_str());
				Refuse(out, 500, "an error inside bb-network; its log says more");
			}
		});
		// What the web server itself refuses, such as a body that is too long.
		server_->set_error_handler([](const In &, Out &out) {
			if (out.body.empty())
				Refuse(out, out.status, out.status == 413 ? "the request is too long" : "not a request that BB understands");
		});

		const auto text_handler = [this](bool tasks, const char *command) {
			return [this, tasks, command](const In &in, Out &out, const httplib::ContentReader &read) {
				if (in.is_multipart_form_data())
					return Refuse(out, 415, "send plain text, not a form");
				std::string text;
				const std::size_t limit = tasks ? kMaxText : kMaxLine - 64; // the agent adds a few words to a command
				bool too_long = false;
				const bool complete = read([&](const char *data, std::size_t size) {
					too_long = text.size() + size > limit;
					if (too_long)
						return false;
					text.append(data, size);
					return true;
				});
				if (!complete) {
					if (too_long || out.status == 413)
						return Refuse(out, 413, "the request is too long");
					return Refuse(out, 400, "the request did not arrive completely");
				}
				// Asked again, because sending the text can take a while.
				const std::optional<Key> key = Login(in, out);
				if (!key)
					return;
				Request request;
				request.source = Source::NETWORK;
				request.network = true;
				request.read_only = key->level != Level::CONTROL;
				if (tasks) {
					if (text.find_first_not_of(" \t\r\n") == std::string::npos)
						return Refuse(out, 400, "there is no task in the request");
					request.line = command;
					request.text = std::move(text);
				} else {
					text.erase(text.find_last_not_of("\r\n") + 1);
					if (text.empty() || text.find_first_of("\r\n") != std::string::npos)
						return Refuse(out, 400, "send one command, on one line");
					request.line = std::move(text);
				}
				Run(in, out, *key, std::move(request));
			};
		};
		server_->Post("/v1/run", text_handler(false, ""));
		server_->Post("/v1/tasks", text_handler(true, "task add"));
		server_->Put("/v1/tasks", text_handler(true, "task load"));
		server_->Get("/v1/status", [this](const In &in, Out &out) {
			connections_.Take(in.remote_addr, in.remote_port);
			GetStatus(out);
		});
		server_->Get(kAssets, [this](const In &in, Out &out) {
			connections_.Take(in.remote_addr, in.remote_port);
			ListAssets(out);
		});
		server_->Put(kAssets + "/.*",
		             [this](const In &in, Out &out, const httplib::ContentReader &read) { PutAsset(in, out, read); });
		server_->Delete(kAssets + "/.*", [this](const In &in, Out &out) {
			connections_.Take(in.remote_addr, in.remote_port);
			DeleteAsset(in, out);
		});
	}

	void ApiServer::ListAssets(Out &out) {
		std::string files;
		for (const Asset &a : assets_.List())
			files += (files.empty() ? "" : ",") + JsonAsset(a);
		out.set_content("{\"ok\":true,\"files\":[" + files + "]}\n", kJson);
	}

	void ApiServer::PutAsset(const In &in, Out &out, const httplib::ContentReader &read) {
		// A file may take longer to arrive than other requests. The key is already checked, there is one upload at a time,
		// and a device that sends nothing for 5 seconds is cut off.
		connections_.Take(in.remote_addr, in.remote_port);
		if (in.is_multipart_form_data())
			return Refuse(out, 415, "send the file itself, not a form");
		AssetStore::Upload upload(assets_, in.path.substr(kAssets.size() + 1));
		const auto end = std::chrono::steady_clock::now() + kUploadTime;
		std::exception_ptr error; // not thrown through the web server
		const bool complete = read([&](const char *data, std::size_t size) {
			if (stopping_ || std::chrono::steady_clock::now() > end)
				return false;
			try {
				upload.Write(data, size);
			} catch (...) {
				error = std::current_exception();
			}
			return !error;
		});
		if (error)
			std::rethrow_exception(error);
		if (!complete)
			return Refuse(out, out.status == 413 ? 413 : 400,
			              out.status == 413 ? "the file is too long" : "the file did not arrive completely");
		const std::optional<Key> key = Login(in, out); // again, because the file can take a while
		if (!key)
			return;
		const Asset asset = upload.Finish();
		Log(in, key->name + ": sent " + asset.path + " (" + std::to_string(asset.size) + " bytes)");
		out.set_content("{\"ok\":true,\"file\":" + JsonAsset(asset) + "}\n", kJson);
	}

	void ApiServer::DeleteAsset(const In &in, Out &out) {
		const std::optional<Key> key = Login(in, out);
		if (!key)
			return;
		const std::string path = in.path.substr(kAssets.size() + 1);
		assets_.Remove(path);
		Log(in, key->name + ": deleted " + path);
		out.set_content(JsonResult(Result::Ok(path + " deleted")), kJson);
	}

	void ApiServer::GetStatus(Out &out) {
		Client client(Source::CLI, agent_);
		out.set_content(JsonStatus(client.GetStatus()), kJson);
	}

	void ApiServer::Run(const In &in, Out &out, const Key &key, Request request) {
		const Connection connection = connections_.Take(in.remote_addr, in.remote_port);
		struct Slot {
			std::atomic<int> &running;
			const int number;
			explicit Slot(std::atomic<int> &r) : running(r), number(++r) {}
			~Slot() { --running; }
		} const slot(running_);
		if (slot.number > kMaxRunning)
			return Refuse(out, 503, "too many commands from the network are running");
		Log(in, key.name + ": " + request.line +
		            (request.text.empty() ? "" : " (" + std::to_string(request.text.size()) + " bytes)"));

		// Leaving this function closes the client, which cancels a command that is still running.
		Client client(Source::NETWORK, agent_);
		client.Start(request);
		std::vector<std::string> output;
		std::size_t size = 0;
		auto checked = std::chrono::steady_clock::now();
		while (true) {
			const std::optional<Result> result = client.Poll([&](const std::string &line) {
				size += line.size() + 1;
				if (size <= kMaxOutput)
					output.push_back(line);
			});
			if (size > kMaxOutput)
				return Refuse(out, 500, "the command printed too much and was stopped");
			if (result) {
				out.status = !result->ok && result->message == kReadOnly ? 403 : 200;
				return out.set_content(JsonResult(*result, output), kJson);
			}
			if (stopping_)
				return Refuse(out, 503, "bb-network is stopping");
			if (connection.Closed())
				return Log(in, key.name + ": hung up, so the command was cancelled");
			const auto now = std::chrono::steady_clock::now();
			if (now - checked > std::chrono::seconds(1)) {
				checked = now;
				const auto keys = keys_.All();
				if (std::none_of(keys.begin(), keys.end(), [&](const Key &k) { return k.hash == key.hash; }))
					return Refuse(out, 401, "the key was removed, so the command was cancelled");
			}
			pollfd fd{client.Fd(), POLLIN, 0};
			poll(&fd, 1, 200);
		}
	}
} // namespace bb
