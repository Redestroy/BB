#include "Request.h"

#include <istream>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace bb::llm {
	namespace {
		constexpr long kMaxSamples = 6'000'000;  // a minute at 96000 a second, and some more
		constexpr long kMaxPicture = 20'000'000; // bytes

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
			else if (kind == "sound" && fields.size() == 3) {
				request.rate = std::stoi(fields[1]);
				const long count = std::stol(fields[2]);
				if (request.rate < 1 || count < 1 || count > kMaxSamples)
					throw std::runtime_error("cannot use this much sound");
				request.sound.resize(static_cast<std::size_t>(count));
				const std::streamsize bytes = count * static_cast<std::streamsize>(sizeof(std::int16_t));
				if (!in.read(reinterpret_cast<char *>(request.sound.data()), bytes))
					throw std::runtime_error("some of the sound is missing");
				break;
			} else if (kind == "picture" && fields.size() == 4) {
				request.width = std::stoi(fields[1]);
				request.height = std::stoi(fields[2]);
				const long bytes = std::stol(fields[3]);
				if (request.width < 1 || request.height < 1 || bytes < 1 || bytes > kMaxPicture)
					throw std::runtime_error("cannot use this picture");
				request.picture.resize(static_cast<std::size_t>(bytes));
				if (!in.read(request.picture.data(), bytes))
					throw std::runtime_error("some of the picture is missing");
				break;
			} else
				throw std::runtime_error("cannot read the line '" + kind + "'");
		}
		if ((request.text.empty() && request.sound.empty()) || request.backends.empty())
			throw std::runtime_error("a request needs a text or sound, and a backend");
		if (!request.picture.empty() && (request.text.empty() || !request.commands.empty()))
			throw std::runtime_error("a picture needs a question about it");
		return request;
	}
} // namespace bb::llm
