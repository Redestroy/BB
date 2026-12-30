#include "PipelineCamera.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <mrs/BuildError.h>

#include "bb/Jpeg.h"

namespace bb {
	namespace {
		constexpr double kRetry = 2;  // s until a camera that failed is tried again
		constexpr double kSilent = 8; // s without a picture that are a failure; some cameras need a few to start
		constexpr double kSettle = 1; // s in which a camera still finds the right brightness, which would look like motion
		constexpr std::size_t kMostBytes = 20'000'000; // in one picture
	} // namespace

	void JpegStream::Restart(std::size_t from) {
		data_.erase(0, data_.find("\xFF\xD8\xFF", from));
		at_ = 2;
		in_pixels_ = false;
	}

	std::optional<std::string> JpegStream::Next() {
		const auto byte = [this](std::size_t i) { return static_cast<unsigned char>(data_[i]); };
		if (at_ == 0 || data_.compare(0, 3, "\xFF\xD8\xFF") != 0) {
			// The last bytes may be the start of a mark.
			const std::string end = data_.substr(data_.size() - std::min<std::size_t>(data_.size(), 2));
			Restart(0);
			if (data_.empty()) {
				data_ = end;
				at_ = 0;
				return std::nullopt;
			}
		}
		while (at_ + 4 <= data_.size() || (at_ + 2 <= data_.size() && byte(at_ + 1) == 0xD9)) {
			if (in_pixels_) {
				at_ = std::min(data_.find('\xFF', at_), data_.size());
				if (at_ + 2 > data_.size())
					break;
			}
			if (byte(at_) != 0xFF) { // not a picture after all
				Restart(at_);
				return Next();
			}
			const unsigned char mark = byte(at_ + 1);
			if (mark == 0xD9) {
				std::string picture = data_.substr(0, at_ + 2);
				data_.erase(0, at_ + 2);
				at_ = 0;
				return picture;
			}
			if (mark == 0xFF)
				++at_; // filling
			else if (mark == 0 || (mark >= 0xD0 && mark <= 0xD7))
				at_ += 2; // still in the pixels
			else {
				if (at_ + 4 > data_.size())
					break;
				at_ += 2 + (static_cast<std::size_t>(byte(at_ + 2)) << 8 | byte(at_ + 3));
				in_pixels_ = mark == 0xDA;
			}
		}
		if (data_.size() > kMostBytes)
			Restart(data_.size());
		return std::nullopt;
	}

	void PipelineCameraNode::Sample(double t, std::vector<MRS::Environment::View> &out) {
		if (!open_)
			return;
		if (!program_) {
			if (t < retry_)
				return;
			retry_ = t + kRetry;
			seen_ = t;
			first_.reset();
			stream_ = {};
			std::vector<std::string> args{"env", "LC_ALL=C", "gst-launch-1.0", "-q"};
			for (std::string &word : Pipeline())
				args.push_back(std::move(word));
			args.insert(args.end(), {"!", "fdsink"});
			try {
				program_ = std::make_unique<ProcessStream>(ProcessSpec{args});
			} catch (const std::exception &e) {
				problem_ = e.what();
			}
			return;
		}

		std::string data;
		const bool runs = program_->Read(data);
		stream_.Add(data);
		// When BB was late, only the newest one counts.
		std::optional<std::string> newest;
		while (auto next = stream_.Next())
			newest = std::move(next);
		if (newest) {
			seen_ = t;
			if (!first_)
				first_ = t;
			if (t - *first_ >= kSettle) {
				problem_.clear();
				try {
					const JpegSize size = ReadJpegSize(*newest);
					out.push_back(ToView({t, LocalName(), size.width, size.height, PictureFormat::JPEG, std::move(*newest)}));
				} catch (const std::exception &) { // a damaged one; the next will do
				}
			}
		}
		if (!runs || t - seen_ > kSilent) {
			problem_ = runs ? "it gives no pictures" : Explain(program_->Errors());
			program_.reset();
			retry_ = t + kRetry;
		}
	}

	std::string PipelineCameraNode::Explain(const std::string &errors) const {
		// "ERROR: from element /GstPipeline:pipeline0/GstV4l2Src:v4l2src0: Cannot identify device '/dev/video9'."
		const std::string start = "ERROR: from element ";
		std::size_t at = errors.find(start);
		if (at != std::string::npos)
			at = errors.find(": ", at + start.size());
		if (at == std::string::npos) {
			const std::string first = errors.substr(0, errors.find('\n'));
			return first.empty() ? "gst-launch-1.0 ended" : first;
		}
		return errors.substr(at + 2, errors.find('\n', at) - at - 2);
	}

	void WebcamNode::OnConfigure() {
		CameraNode::OnConfigure();
		const auto type = MRS::Port::PortType::FromName(GetParams().Text("port"));
		if (!type)
			throw MRS::BuildError("needs a parameter `port`");
		DeclarePort("port", *type, GetParams().Text("address"), false);
	}

	std::vector<std::string> WebcamNode::Pipeline() const {
		const auto whole = [](double value) { return std::to_string(std::lround(value)); };
		// Most cameras make 30 pictures a second whatever is asked, so the rest is dropped here.
		return {"v4l2src",
		        "device=/dev/" + GetParams().Text("device"),
		        "!",
		        "image/jpeg,width=" + whole(settings_.width) + ",height=" + whole(settings_.height),
		        "!",
		        "videorate",
		        "drop-only=true",
		        "!",
		        "image/jpeg,framerate=" + whole(settings_.rate * 10) + "/10"};
	}

	std::string WebcamNode::Explain(const std::string &errors) const {
		if (errors.find("not-negotiated") != std::string::npos)
			return "it has no JPEG pictures of " + std::to_string(std::lround(settings_.width)) + "x" +
			       std::to_string(std::lround(settings_.height)) + "; [webcam] in camera.conf sets the size";
		return PipelineCameraNode::Explain(errors);
	}
} // namespace bb
