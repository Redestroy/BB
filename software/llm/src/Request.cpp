#include "Request.h"

#include <istream>
#include <stdexcept>

namespace bb::llm {
	Request ReadRequest(std::istream &in) {
		Request request;
		for (std::string line; std::getline(in, line);) {
			std::vector<std::string> fields(1);
			for (const char c : line)
				if (c == '\t')
					fields.emplace_back();
				else
					fields.back() += c;
			const std::string &kind = fields[0];
			if (kind == "text" && fields.size() == 2)
				request.text = fields[1];
			else if (kind == "command" && fields.size() == 4)
				request.commands.push_back({fields[1], fields[2], fields[3]});
			else if ((kind == "names" || kind == "private") && fields.size() > 3)
				request.names.push_back({fields[1], fields[2], {fields.begin() + 3, fields.end()}, kind == "private"});
			else if (kind == "backend" && fields.size() == 7)
				request.backends.push_back(
				    {fields[1], fields[2], fields[3], fields[4], std::stoi(fields[5]), fields[6] == "private"});
			else
				throw std::runtime_error("cannot read the line '" + kind + "'");
		}
		if (request.text.empty() || request.commands.empty() || request.backends.empty())
			throw std::runtime_error("a request needs a text, commands and a backend");
		return request;
	}
} // namespace bb::llm
