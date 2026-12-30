#include "Tool.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "VirtualCamera.h"
#include "bb/Process.h"

namespace bb {
	namespace {
		namespace fs = std::filesystem;
		constexpr std::size_t kMostText = 1024 * 1024; // bytes; every line also goes to the client

		// A folder that only BB's user can open, and that goes away with this.
		class Workplace {
		  public:
			Workplace() {
				std::error_code error;
				std::string name = (fs::is_directory("/dev/shm", error) ? "/dev/shm" : fs::temp_directory_path().string());
				name += "/bb-tool-XXXXXX";
				if (!mkdtemp(name.data()))
					throw std::runtime_error(std::string("cannot make a folder for the photo: ") + std::strerror(errno));
				path_ = name;
			}
			~Workplace() {
				std::error_code error;
				fs::remove_all(path_, error);
			}
			Workplace(const Workplace &) = delete;
			Workplace &operator=(const Workplace &) = delete;
			std::string Photo() const { return path_ + "/photo.jpg"; }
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
			ToolJob(std::string name, const ToolSettings &tool, const std::string &folder, const std::string &photo,
			        ToolDone done)
			    : name_(std::move(name)), done_(std::move(done)) {
				std::ofstream file(files_.Photo(), std::ios::binary);
				file.write(photo.data(), static_cast<std::streamsize>(photo.size()));
				file.close();
				if (!file)
					throw std::runtime_error("no room for the photo in memory");
				std::vector<std::string> run = tool.run;
				for (std::string &word : run) {
					Replace(word, "{photo}", files_.Photo());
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
				PictureStore::Pointer changed;
				if (std::error_code error; fs::exists(files_.Result(), error)) {
					try {
						changed = std::make_shared<const Picture>(ReadPicture(files_.Result()));
					} catch (const std::exception &e) {
						return Result::Error(name_ + " made no usable photo: " + e.what());
					}
				}
				return done_(text_, changed);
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

	std::unique_ptr<Job> RunTool(const std::string &name, const ToolSettings &tool, const std::string &folder,
	                             const std::string &photo, ToolDone done) {
		return std::make_unique<ToolJob>(name, tool, folder, photo, std::move(done));
	}
} // namespace bb
