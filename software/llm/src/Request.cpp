#include "Request.h"

#include <istream>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace bb::llm {
	namespace {
		// Always with a point, whatever the system's language.
		double Number(const std::string &text) {
			std::istringstream words(text);
			words.imbue(std::locale::classic());
			double number = 0;
			if (!(words >> number) || !words.eof() || number < 0)
				throw std::runtime_error("'" + text + "' is not a number");
			return number;
		}
	} // namespace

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
			else if (kind == "backend" && fields.size() == 11) {
				BackendInfo backend{fields[1], fields[3], fields[4]};
				backend.claude = fields[2] == "claude";
				backend.effort = fields[5];
				backend.timeout = std::stoi(fields[6]);
				backend.is_private = fields[7] == "private";
				backend.key_file = fields[8];
				backend.price = {Number(fields[9]), Number(fields[10])};
				request.backends.push_back(backend);
			} else if (kind == "limits" && fields.size() == 4)
				request.limits = {Number(fields[1]), Number(fields[2]), std::stoi(fields[3])};
			else
				throw std::runtime_error("cannot read the line '" + kind + "'");
		}
		if (request.text.empty() || request.commands.empty() || request.backends.empty())
			throw std::runtime_error("a request needs a text, commands and a backend");
		return request;
	}
} // namespace bb::llm
