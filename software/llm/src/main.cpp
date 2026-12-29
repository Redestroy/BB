// bb-llm: asks a language model what a text means as BB commands. The agent starts it for each request, so that waiting
// for the model holds nothing up. Request.h has the format.
#include <cstdio>
#include <exception>
#include <iostream>

#include "Interpret.h"

int main(int argc, char **) {
	if (argc > 1) {
		std::fputs("bb-llm is started by bb-agent and takes no arguments; use: bb run do \"TEXT\"\n", stderr);
		return 2;
	}
	try {
		return bb::llm::Interpret(bb::llm::ReadRequest(std::cin), std::cout) ? 0 : 1;
	} catch (const std::exception &e) {
		std::fprintf(stderr, "%s\n", e.what());
		return 2;
	}
}
