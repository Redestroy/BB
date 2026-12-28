#include "bb/Command.h"

#include <stdexcept>

#include "bb/Text.h"

namespace bb {
	void CommandRegistry::Add(Command command) {
		const std::vector<std::string> words = SplitWords(command.name);
		std::string plain;
		for (const std::string &word : words)
			plain += (plain.empty() ? "" : " ") + word;
		if (words.empty() || plain != command.name || !command.run)
			throw std::logic_error("bad command '" + command.name + "'");
		const std::string name = command.name;
		if (!commands_.emplace(name, std::move(command)).second)
			throw std::logic_error("command '" + name + "' added twice");
	}

	const Command *CommandRegistry::Find(const std::vector<std::string> &words, std::vector<std::string> &args) const {
		const Command *found = nullptr;
		std::string name;
		for (std::size_t n = 0; n < words.size(); ++n) {
			name += (n ? " " : "") + words[n];
			const auto it = commands_.find(name);
			if (it == commands_.end())
				continue;
			found = &it->second;
			args.assign(words.begin() + static_cast<std::ptrdiff_t>(n) + 1, words.end());
		}
		return found;
	}
} // namespace bb
