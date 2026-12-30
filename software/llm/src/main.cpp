// bb-llm: asks a language model what a text means as BB commands, or a speech service what was said. The agent starts it for each
// request, so that waiting for the model holds nothing up. Request.h has the format.
#include <cstdio>
#include <exception>
#include <iostream>
#include <string>

#include "Interpret.h"

int main(int argc, char **argv) {
	const bool show = argc == 2 && std::string(argv[1]) == "--prompt";
	if (argc > 1 && !show) {
		std::fputs("bb-llm is started by bb-agent; use: bb run do \"TEXT\"\n"
		           "--prompt reads a request and prints what a model would be told\n",
		           stderr);
		return 2;
	}
	try {
		const bb::llm::Request request = bb::llm::ReadRequest(std::cin);
		if (show) {
			std::cout << bb::llm::ShowPrompt(request);
			return 0;
		}
		return bb::llm::Interpret(request, std::cout) ? 0 : 1;
	} catch (const std::exception &e) {
		std::fprintf(stderr, "%s\n", e.what());
		return 2;
	}
}
