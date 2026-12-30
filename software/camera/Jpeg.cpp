#include "bb/Jpeg.h"

#include <algorithm>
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
			// Shrunk by `divide`: 1, 2, 4 or 8.
			template <class Image> Image Unpack(int divide, int format) {
				const tjscalingfactor scale{1, divide};
				Check(tj3SetScalingFactor(handle_.get(), scale));
				const JpegSize size = Size();
				Image image;
				image.width = TJSCALED(size.width, scale);
				image.height = TJSCALED(size.height, scale);
				image.pixels.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height));
				Check(tj3Decompress8(handle_.get(), data_, bytes_, reinterpret_cast<unsigned char *>(image.pixels.data()), 0,
				                     format));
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
		return decoder.Unpack<GreyImage>(divide, TJPF_GRAY);
	}

	ColorImage ReadColor(const std::string &jpeg, int most_width, int most_height) {
		Decoder decoder(jpeg);
		const JpegSize size = decoder.Size();
		const double scale =
		    std::min(static_cast<double>(most_width) / size.width, static_cast<double>(most_height) / size.height);
		ColorImage to;
		to.width = std::max(1, static_cast<int>(size.width * scale + 0.5));
		to.height = std::max(1, static_cast<int>(size.height * scale + 0.5));
		int divide = 8;
		while (divide > 1 && size.width / divide < to.width)
			divide /= 2;
		static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "BGRA is 0xAARRGGBB only then");
		const auto from = decoder.Unpack<ColorImage>(divide, TJPF_BGRA);

		// Each new pixel is a mix of the four around its middle in the unpacked picture.
		struct Step {
			int first, second;
			std::uint32_t part; // of the second one, of 256
		};
		const auto steps = [](int count, int available) {
			std::vector<Step> all(static_cast<std::size_t>(count));
			for (int i = 0; i < count; ++i) {
				const double at = std::clamp((i + 0.5) * available / count - 0.5, 0.0, available - 1.0);
				const int first = static_cast<int>(at);
				all[static_cast<std::size_t>(i)] = {first, std::min(first + 1, available - 1),
				                                    static_cast<std::uint32_t>((at - first) * 256)};
			}
			return all;
		};
		// Two colours at a time, with room for the product above each.
		const auto mix = [](std::uint32_t a, std::uint32_t b, std::uint32_t part) {
			const std::uint32_t low = 0x00FF00FF;
			return (((a & low) * (256 - part) + (b & low) * part) >> 8 & low) |
			       (((a >> 8 & low) * (256 - part) + (b >> 8 & low) * part) & ~low);
		};
		const std::vector<Step> columns = steps(to.width, from.width), rows = steps(to.height, from.height);
		to.pixels.reserve(static_cast<std::size_t>(to.width) * static_cast<std::size_t>(to.height));
		for (const Step &y : rows) {
			const std::uint32_t *upper = from.pixels.data() + static_cast<std::ptrdiff_t>(y.first) * from.width;
			const std::uint32_t *lower = from.pixels.data() + static_cast<std::ptrdiff_t>(y.second) * from.width;
			for (const Step &x : columns)
				to.pixels.push_back(0xFF000000 | mix(mix(upper[x.first], upper[x.second], x.part),
				                                     mix(lower[x.first], lower[x.second], x.part), y.part));
		}
		return to;
	}
} // namespace bb
