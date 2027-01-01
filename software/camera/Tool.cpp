#include "Tool.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "VirtualCamera.h"
#include "bb/Agent.h"
#include "bb/ConfigFile.h"
#include "bb/Devices.h"
#include "bb/Process.h"
#include "bb/Text.h"

namespace bb {
	namespace {
		namespace fs = std::filesystem;
		constexpr std::size_t kMostText = 1024 * 1024; // bytes; every line also goes to the client
		constexpr std::size_t kMostSubtitle = 500;

		// No more than so many bytes, and no part of a character at the end.
		std::string Shortened(const std::string &text, std::size_t most) {
			if (text.size() <= most)
				return text;
			while (most > 0 && (static_cast<unsigned char>(text[most]) & 0xC0) == 0x80)
				--most;
			return text.substr(0, most) + " ...";
		}

		// A folder that only BB's user can open, and that goes away with this.
		class Workplace {
		  public:
			Workplace() {
				std::error_code error;
				std::string name = (fs::is_directory("/dev/shm", error) ? "/dev/shm" : fs::temp_directory_path().string());
				name += "/bb-tool-XXXXXX";
				if (!mkdtemp(name.data()))
					throw std::runtime_error(std::string("cannot make a folder for the data: ") + std::strerror(errno));
				path_ = name;
			}
			~Workplace() {
				std::error_code error;
				fs::remove_all(path_, error);
			}
			Workplace(const Workplace &) = delete;
			Workplace &operator=(const Workplace &) = delete;
			std::string Data(const std::string &ending) const { return path_ + "/data." + ending; }
			std::string Result() const { return path_ + "/result.jpg"; }

		  private:
			std::string path_;
		};

		void Replace(std::string &word, const std::string &name, const std::string &value) {
			for (std::size_t at = 0; (at = word.find(name, at)) != std::string::npos; at += value.size())
				word.replace(at, name.size(), value);
		}

		class ToolJob : public Job {
		  public:
			ToolJob(std::string name, const ToolSettings &tool, const std::string &folder, const ToolInput &input, ToolDone done)
			    : name_(std::move(name)), done_(std::move(done)) {
				const std::string path = files_.Data(input.ending);
				std::ofstream file(path, std::ios::binary);
				file.write(input.data.data(), static_cast<std::streamsize>(input.data.size()));
				file.close();
				if (!file)
					throw std::runtime_error("no room for the data in memory");
				std::vector<std::string> run = tool.run;
				for (std::string &word : run) {
					Replace(word, "{photo}", path);
					Replace(word, "{data}", path);
					Replace(word, "{result}", files_.Result());
				}
				program_ = StartProcess({run, folder, tool.timeout});
			}

			std::optional<Result> Poll(const Print &print) override {
				const std::optional<Result> ended = program_->Poll([&](const std::string &line) {
					if (text_.size() + line.size() > kMostText)
						full_ = true;
					if (full_)
						return;
					print(line);
					text_ += (text_.empty() ? "" : "\n") + line;
				});
				if (full_)
					return Result::Error(name_ + " wrote too much and was stopped");
				if (!ended)
					return std::nullopt;
				if (!ended->ok)
					return Result::Error(name_ + ": " + ended->message);
				PictureStore::Pointer made;
				if (std::error_code error; fs::exists(files_.Result(), error)) {
					try {
						made = std::make_shared<const Picture>(ReadPicture(files_.Result()));
					} catch (const std::exception &e) {
						return Result::Error(name_ + " made no usable picture: " + e.what());
					}
				}
				return done_(text_, made);
			}

		  private:
			const std::string name_;
			const ToolDone done_;
			const Workplace files_;
			std::unique_ptr<Job> program_; // after files_, so that it stops first
			std::string text_;
			bool full_ = false;
		};
	} // namespace

	void SetTool(const Agent &agent, ToolSettings &tool, const std::string &data, const std::string &key,
	             const std::string &value) {
		if (key == "run") {
			tool.run = SplitWords(value);
			if (tool.run.empty() || tool.run[0].empty())
				throw std::runtime_error("no program given");
			// As for `exec`: a name alone is looked up in $PATH; a path starts at the config folder.
			if (tool.run[0].find('/') != std::string::npos)
				tool.run[0] = agent.Path(HomePath(tool.run[0]));
			if (value.find("{" + data + "}") == std::string::npos)
				throw std::runtime_error("run needs {" + data + "}, where the program finds the " + data);
		} else if (key == "timeout")
			tool.timeout = ReadNumber(value, 1, 3600);
		else if (key == "help")
			tool.help = value;
		else
			throw std::runtime_error("unknown setting '" + key + "'");
	}

	std::unique_ptr<Job> RunTool(const std::string &name, const ToolSettings &tool, const std::string &folder,
	                             const ToolInput &input, ToolDone done) {
		return std::make_unique<ToolJob>(name, tool, folder, input, std::move(done));
	}

	Result ShowFindings(Agent &agent, const std::string &caption, const std::string &text, const PictureStore::Pointer &made) {
		const bool shown = !made || agent.Show({caption, made->data});
		try {
			if (!text.empty())
				FindDevice<DisplayNode>(agent.Head()).ShowText(Shortened(text, kMostSubtitle));
		} catch (const std::exception &) {
			// Without a display, the printed text is all there is.
		}
		return Result::Ok(shown ? "" : "the picture that it made is too large for the display");
	}
} // namespace bb
