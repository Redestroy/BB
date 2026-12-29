#pragma once
// What the basic commands may use: commands.conf, and commands.local.conf over it. config/README.md has the format.
#include <map>
#include <string>
#include <vector>

namespace bb {
	class Agent;

	struct ProgramConfig {
		std::vector<std::string> run;
		std::string folder;     // working directory, or empty
		bool arguments = false; // the command may add arguments
		double timeout = 0.0;   // s; 0 for none
		std::string help;
	};

	struct ApiConfig {
		enum class Send { QUERY, FORM, JSON };
		std::string url;
		std::string method; // empty: GET for QUERY, else POST
		Send send = Send::QUERY;
		std::string key_file; // HTTP header lines with the key, or empty
		double timeout = 30.0;
		std::string help;
	};

	struct CommandConfig {
		std::map<std::string, std::vector<std::string>> players; // the program for a type of file, by its extension
		std::map<std::string, ProgramConfig> programs;
		std::map<std::string, ApiConfig> apis;
	};

	// Read again for every command, so that a change needs no restart. Throws std::runtime_error, with the file and line
	// of a mistake.
	CommandConfig ReadCommandConfig(const Agent &agent);
} // namespace bb
