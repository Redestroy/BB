#include "VoiceConfig.h"

#include <filesystem>
#include <sstream>
#include <stdexcept>

#include "bb/Agent.h"
#include "bb/ConfigFile.h"

namespace bb {
	namespace {
		void SetService(LlmBackend &service, const std::string &key, const std::string &value) {
			if (key == "price")
				service.price = llm::Price{ReadNumber(value, 0, 100), 0};
			else if (key == "type" || key == "effort") // only language models have them
				throw std::runtime_error("unknown setting '" + key + "'");
			else
				SetBackend(service, key, value);
		}

		void SetListen(VoiceConfig &config, const std::string &key, const std::string &value) {
			if (key == "use")
				config.use = ReadList(value);
			else if (key == "wait")
				config.wait = ReadNumber(value, 1, 60);
			else if (key == "longest")
				config.longest = ReadNumber(value, 1, 60);
			else if (key == "before")
				config.before = ReadNumber(value, 0, 5);
			else if (key == "loud") {
				if (value != "yes" && value != "no")
					throw std::runtime_error("loud is yes or no");
				config.loud = value == "yes";
			} else
				throw std::runtime_error("unknown setting '" + key + "'");
		}
	} // namespace

	VoiceConfig ReadVoiceConfig(const Agent &agent) {
		VoiceConfig config;
		for (const std::string file : {"voice.conf", "voice.local.conf"}) {
			if (!std::filesystem::exists(agent.Path(file)))
				continue;
			ReadConfigFile(agent, file, [&config](const std::string &header) -> SetValue {
				std::istringstream words(header);
				std::string kind, name, rest;
				words >> kind >> name >> rest;
				if (kind == "service" && !name.empty() && rest.empty())
					return [&service = config.services[name]](const std::string &key, const std::string &value) {
						SetService(service, key, value);
					};
				if (kind == "listen" && name.empty())
					return [&config](const std::string &key, const std::string &value) { SetListen(config, key, value); };
				throw std::runtime_error("a section is [service NAME] or [listen]");
			});
		}
		for (const auto &[name, service] : config.services)
			CheckBackend(service, "[service " + name + "] in voice.conf");
		for (const std::string &name : config.use)
			if (!config.services.count(name))
				throw std::runtime_error("[listen] in voice.conf uses '" + name + "', but there is no [service " + name + "]");
		return config;
	}
} // namespace bb
