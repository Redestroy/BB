#pragma once
// The network command API: HTTPS requests in, commands for the agent out. README.md in software/network describes it.
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "Assets.h"
#include "Certificates.h"
#include "Connections.h"
#include "Keys.h"
#include "bb/Protocol.h"

namespace httplib {
	struct Request;
	struct Response;
	class SSLServer;
	class ContentReader;
} // namespace httplib

namespace bb {
	class ApiServer {
	  public:
		// Listens on the port of every IPv4 address; 0 picks a free port. `agent` is the agent's socket, `assets`
		// the assets folder. Throws std::runtime_error.
		ApiServer(KeyStore keys, const ServerCertificate &certificate, int port, std::string agent, std::string assets,
		          std::chrono::milliseconds request_limit = std::chrono::seconds(20));
		// Cancels the commands that are running for devices.
		~ApiServer();
		ApiServer(const ApiServer &) = delete;
		ApiServer &operator=(const ApiServer &) = delete;

		int Port() const { return port_; }
		void SetCertificate(const ServerCertificate &certificate);
		// Call it about once a second.
		void Tick();

	  private:
		using In = httplib::Request;
		using Out = httplib::Response;

		void Route();
		// The key of a request, or null after answering why not.
		std::optional<Key> Login(const In &in, Out &out);
		void Run(const In &in, Out &out, const Key &key, Request request);
		void GetStatus(Out &out);
		void ListAssets(Out &out);
		void PutAsset(const In &in, Out &out, const httplib::ContentReader &read);
		void DeleteAsset(const In &in, Out &out);

		const KeyStore keys_;
		const std::string agent_;
		AssetStore assets_;
		Connections connections_;
		std::unique_ptr<httplib::SSLServer> server_;
		int port_ = 0;
		std::atomic<bool> stopping_{false};
		std::atomic<int> running_{0};

		struct Failures {
			int count = 0;
			std::chrono::steady_clock::time_point since;
		};
		std::mutex failures_mutex_;
		std::map<std::string, Failures> failures_; // wrong keys, by address

		std::thread thread_;
	};
} // namespace bb
