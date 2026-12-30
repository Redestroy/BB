#include "Jpeg.h"

#include <memory>
#include <stdexcept>

#include <turbojpeg.h>

namespace bb {
	namespace {
		constexpr int kMostPixels = 50'000'000;

		struct Close {
			void operator()(void *handle) const { tj3Destroy(handle); }
		};

		// A decoder that has read the picture's header.
		class Decoder {
		  public:
			explicit Decoder(const std::string &jpeg)
			    : handle_(tj3Init(TJINIT_DECOMPRESS)), data_(reinterpret_cast<const unsigned char *>(jpeg.data())),
			      bytes_(jpeg.size()) {
				if (!handle_)
					throw std::runtime_error("no memory for a picture");
				tj3Set(handle_.get(), TJPARAM_MAXPIXELS, kMostPixels);
				// A small file can ask for endless passes over a large picture.
				tj3Set(handle_.get(), TJPARAM_SCANLIMIT, 100);
				Check(tj3DecompressHeader(handle_.get(), data_, bytes_));
			}
			JpegSize Size() const {
				const JpegSize size{tj3Get(handle_.get(), TJPARAM_JPEGWIDTH), tj3Get(handle_.get(), TJPARAM_JPEGHEIGHT)};
				if (size.width < 1 || size.height < 1 || static_cast<long long>(size.width) * size.height > kMostPixels)
					throw std::runtime_error("a JPEG picture that is too large");
				return size;
			}
			GreyImage Grey(int divide) {
				const tjscalingfactor scale{1, divide};
				Check(tj3SetScalingFactor(handle_.get(), scale));
				const JpegSize size = Size();
				GreyImage image;
				image.width = TJSCALED(size.width, scale);
				image.height = TJSCALED(size.height, scale);
				image.pixels.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height));
				Check(tj3Decompress8(handle_.get(), data_, bytes_, image.pixels.data(), 0, TJPF_GRAY));
				return image;
			}

		  private:
			// A warning is about a picture that is damaged but still there, as webcams send now and then.
			void Check(int result) const {
				if (result != 0 && tj3GetErrorCode(handle_.get()) != TJERR_WARNING)
					throw std::runtime_error(std::string("not a JPEG picture that BB can read: ") +
					                         tj3GetErrorStr(handle_.get()));
			}

			std::unique_ptr<void, Close> handle_;
			const unsigned char *data_;
			std::size_t bytes_;
		};
	} // namespace

	JpegSize ReadJpegSize(const std::string &jpeg) {
		return Decoder(jpeg).Size();
	}

	GreyImage ReadGrey(const std::string &jpeg, int least_width) {
		Decoder decoder(jpeg);
		int divide = 8;
		while (divide > 1 && decoder.Size().width / divide < least_width)
			divide /= 2;
		return decoder.Grey(divide);
	}
} // namespace bb
