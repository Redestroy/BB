#include "bb/display/ScreenPort.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <linux/fb.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <stdexcept>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include "bb/Text.h"

namespace bb::display {
	namespace {
		// The text console the program was started on. In graphics mode Linux leaves the screen alone: no text, no cursor.
		// Started any other way, for example over SSH, there is none and this does nothing.
		class Console {
		  public:
			Console() {
				struct stat info;
				if (fstat(STDIN_FILENO, &info) != 0 || !S_ISCHR(info.st_mode) || major(info.st_rdev) != 4 ||
				    ioctl(STDIN_FILENO, KDGETMODE, &mode_) != 0)
					return;
				number_ = static_cast<int>(minor(info.st_rdev));
				ioctl(STDIN_FILENO, KDSETMODE, KD_GRAPHICS);
			}
			~Console() {
				if (number_)
					ioctl(STDIN_FILENO, KDSETMODE, mode_);
			}
			Console(const Console &) = delete;
			Console &operator=(const Console &) = delete;

			// Ctrl-Alt-F2 and the like switch to another console, or to the desktop.
			bool InFront() const {
				vt_stat state{};
				return !number_ || ioctl(STDIN_FILENO, VT_GETSTATE, &state) != 0 || state.v_active == number_;
			}

		  private:
			int number_ = 0;
			int mode_ = KD_TEXT;
		};

		class FramebufferScreen : public ScreenPort {
		  public:
			explicit FramebufferScreen(const std::string &path) {
				const auto fail = [&](const std::string &what) {
					const std::string reason = std::strerror(errno);
					Close();
					throw std::runtime_error(what + " " + path + ": " + reason);
				};
				fd_ = open(path.c_str(), O_RDWR | O_CLOEXEC);
				if (fd_ < 0)
					fail("cannot open");
				fb_fix_screeninfo fixed{};
				if (ioctl(fd_, FBIOGET_VSCREENINFO, &info_) != 0 || ioctl(fd_, FBIOGET_FSCREENINFO, &fixed) != 0)
					fail("cannot read the format of");
				if ((info_.bits_per_pixel != 32 && info_.bits_per_pixel != 16) || fixed.visual != FB_VISUAL_TRUECOLOR) {
					errno = ENOTSUP;
					fail("BB needs 16 or 32 bits per pixel on");
				}
				stride_ = fixed.line_length;
				length_ = static_cast<std::size_t>(stride_) * (info_.yoffset + info_.yres);
				void *memory = mmap(nullptr, length_, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
				if (memory == MAP_FAILED)
					fail("cannot write to");
				memory_ = static_cast<unsigned char *>(memory);
			}
			~FramebufferScreen() override {
				if (InFront())
					Write(Image(GetSize().width, GetSize().height, kBlack), 0, GetSize().height);
				Close();
			}

			Size GetSize() const override { return {static_cast<int>(info_.xres), static_cast<int>(info_.yres)}; }

			void Write(const Image &picture, int first, int rows) override {
				const std::size_t bytes = info_.bits_per_pixel / 8;
				// The usual format is the one of Color. Its highest byte is unused, or solid.
				const bool same = bytes == 4 && info_.red.offset == 16 && info_.green.offset == 8 && info_.blue.offset == 0 &&
				                  info_.red.length == 8 && info_.green.length == 8 && info_.blue.length == 8;
				for (int y = first; y < first + rows; ++y) {
					unsigned char *row =
					    memory_ + (info_.yoffset + static_cast<std::size_t>(y)) * stride_ + info_.xoffset * bytes;
					const Color *from = picture.Row(y);
					if (same) {
						std::memcpy(row, from, static_cast<std::size_t>(picture.Width()) * bytes);
						continue;
					}
					for (int x = 0; x < picture.Width(); ++x) {
						const std::uint32_t pixel = Part(from[x] >> 16, info_.red) | Part(from[x] >> 8, info_.green) |
						                            Part(from[x], info_.blue) | Part(0xFF, info_.transp);
						std::memcpy(row + static_cast<std::size_t>(x) * bytes, &pixel, bytes); // little-endian, as all of BB
					}
				}
			}

			bool Ready() override { return InFront(); }

		  private:
			bool InFront() const { return console_.InFront(); }
			static std::uint32_t Part(std::uint32_t value, const fb_bitfield &field) {
				return field.length ? (value & 0xFF) >> (8 - field.length) << field.offset : 0;
			}
			void Close() {
				if (memory_)
					munmap(memory_, length_);
				if (fd_ >= 0)
					close(fd_);
			}

			Console console_; // restored after the screen is black
			int fd_ = -1;
			fb_var_screeninfo info_{};
			std::size_t stride_ = 0, length_ = 0;
			unsigned char *memory_ = nullptr;
		};

		class FileScreen : public ScreenPort {
		  public:
			FileScreen(std::string path, Size size) : path_(std::move(path)), size_(size) {}
			Size GetSize() const override { return size_; }

			void Write(const Image &picture, int, int) override {
				std::string data = "P6\n" + std::to_string(size_.width) + " " + std::to_string(size_.height) + "\n255\n";
				for (int y = 0; y < size_.height; ++y)
					for (int x = 0; x < size_.width; ++x)
						for (const int shift : {16, 8, 0})
							data += static_cast<char>(picture.Row(y)[x] >> shift & 0xFF);
				// Renamed when it is complete, so that a viewer never reads half a picture.
				const std::string part = path_ + ".part";
				std::ofstream file(part, std::ios::binary);
				file << data;
				file.close();
				if (!file || std::rename(part.c_str(), path_.c_str()) != 0)
					throw std::runtime_error("cannot write " + path_);
			}

		  private:
			std::string path_;
			Size size_;
		};
	} // namespace

	std::unique_ptr<ScreenPort> OpenScreen(const std::string &name) {
		const std::vector<std::string> words = SplitWords(name);
		if (words.size() == 2 && words[0] == "framebuffer")
			return std::make_unique<FramebufferScreen>(words[1]);
		Size size;
		char more = 0;
		if (words.size() == 3 && words[0] == "file" &&
		    std::sscanf(words[2].c_str(), "%dx%d%c", &size.width, &size.height, &more) == 2 && size.width > 0 &&
		    size.height > 0 && size.width <= 8192 && size.height <= 8192)
			return std::make_unique<FileScreen>(words[1], size);
		throw std::runtime_error("a screen is 'framebuffer PATH' or 'file PATH WIDTHxHEIGHT', not '" + name + "'");
	}
} // namespace bb::display
