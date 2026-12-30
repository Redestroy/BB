#pragma once
// What the agent and bb-llm say to each other. The agent writes a request to the program's standard input and reads the
// answer from its output. Both are lines of tab-separated fields, so the agent needs no JSON.
//
//   text <text>                                                        what the person said
//   command <name> <usage> <help>                                      one the model may choose; one line each. Without
//                                                                      any, the text is a question to answer in words
//   names <command> <WORD> <name> ...                                  what can stand for a word in its usage
//   private <command> <WORD> <name> ...                                the same, but only for backends that are `private`
//   backend <name> <openai|claude> <url> <model> <effort> <timeout in s> <private|cloud> <key file> <price in> <price out>
//                                                                      asked in this order until one answers
//   limits <dollars a day> <dollars a month> <requests a minute>       for each backend that has a price
//   sound <samples a second> <samples>                                 speech to turn into text, in place of `text`. The
//                                                                      last line; the samples follow, with 16 bits each.
//                                                                      <price in> is then dollars for an hour of sound
//   picture <width> <height> <bytes>                                   what the text asks about: a JPEG file, which follows
//                                                                      this last line
//
// The answer:
//
//   failed <backend> <reason>             for each backend that gave no usable answer
//   used <backend> <model> <in> <out>     the one that did, and its tokens
//   kind commands|question|unclear
//   run <command line>                    for `commands`, one line each, in order
//   answer <line>                         for a question, instead of `kind`
//   heard <text>                          for sound: what was said, or nothing
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

#include "Usage.h"

namespace bb::llm {
	struct CommandInfo {
		std::string name, usage, help;
	};
	struct Names {
		std::string command, word;
		std::vector<std::string> names;
		bool is_private = false;
	};
	struct BackendInfo {
		std::string name, url, model;
		bool claude = false;     // its interface: Claude's own, or the OpenAI-style one
		std::string effort;      // reasoning_effort, or empty to leave it to the model
		int timeout = 30;        // s, for the whole answer
		bool is_private = false; // may get private names
		std::string key_file;    // with the header lines that hold the key, or empty
		Price price;

		bool Paid() const { return price.in > 0 || price.out > 0; }
	};
	struct Request {
		std::string text;
		std::vector<CommandInfo> commands;
		std::vector<Names> names;
		std::vector<BackendInfo> backends;
		Limits limits;
		int rate = 0; // samples a second of `sound`, or 0 when there is a text
		std::vector<std::int16_t> sound;
		std::string picture; // a JPEG file, or empty
		int width = 0, height = 0;
	};

	// Throws std::runtime_error for a line that it does not know.
	Request ReadRequest(std::istream &in);
} // namespace bb::llm
