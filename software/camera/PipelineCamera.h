#pragma once
// Cameras whose pictures come from the program gst-launch-1.0 (GStreamer), so that one that hangs cannot stop BB.
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "bb/Camera.h"
#include "bb/Process.h"

namespace bb {
	// Finds the JPEG pictures in a stream of them, one behind the other.
	class JpegStream {
	  public:
		void Add(const std::string &data) { data_ += data; }
		// The next picture that is complete. What is not part of one is left out.
		std::optional<std::string> Next();

	  private:
		void Restart(std::size_t from);

		std::string data_;       // from the start of a picture, or empty
		std::size_t at_ = 0;     // how far it was looked at
		bool in_pixels_ = false; // between the segments of the file, which have a length, or in what they describe
	};

	// Runs a pipeline that ends in JPEG pictures, and starts it again when it fails.
	class PipelineCameraNode : public CameraNode {
	  public:
		// Closed until this is called: a camera takes memory, processor time and USB bandwidth.
		void Open() { open_ = true; }
		bool IsOpen() const { return open_; }
		// Why there are no pictures, or empty.
		std::string Problem() const override { return problem_; }
		std::string Unused() const override { return open_ ? "" : "not used"; }

		void Sample(double t, std::vector<MRS::Environment::View> &out) override;

	  protected:
		// The words after gst-launch-1.0, without the end of the pipeline, which gives the pictures to BB.
		virtual std::vector<std::string> Pipeline() const = 0;
		// From what the program wrote before it ended.
		virtual std::string Explain(const std::string &errors) const;
		// Seconds without a picture that are a failure. Some webcams need a few to start.
		virtual double Patience() const { return 8; }
		// Whether the program that runs, or ended last, has given a picture.
		bool GavePictures() const { return first_.has_value(); }

	  private:
		bool open_ = false;
		std::unique_ptr<ProcessStream> program_;
		JpegStream stream_;
		std::string problem_;
		double retry_ = 0, seen_ = 0; // s
		std::optional<double> first_; // s, when the first picture came
	};

	struct WebcamSettings {
		double width = 640, height = 480;
		double rate = 5; // pictures a second
	};

	// A camera from the port scan. BB can use those on USB that make the JPEG pictures themselves.
	class WebcamNode : public PipelineCameraNode {
	  public:
		static constexpr const char *kType = "camera.linux";

		explicit WebcamNode(WebcamSettings settings) : settings_(settings) {}
		// Whether BB can use it, which does not say that it works.
		bool Supported() const { return GetParams().Text("port") == "USB"; }
		std::string Unused() const override {
			return Supported() ? PipelineCameraNode::Unused() : "BB can use only cameras on USB yet";
		}

	  protected:
		void OnConfigure() override;
		std::vector<std::string> Pipeline() const override;
		std::string Explain(const std::string &errors) const override;

	  private:
		WebcamSettings settings_;
	};

	struct StreamSettings {
		std::string url;      // rtsp:// or rtsps://, without a login
		std::string key_file; // with the lines `user: NAME` and `password: WORD`, or empty
		double width = 640;   // pixels; the height follows from the shape of the picture
		double rate = 5;      // pictures a second
	};
	// The streams in camera.conf, by the name of their camera.
	using Streams = std::map<std::string, StreamSettings>;

	// A camera that sends its pictures over the network as an RTSP stream, such as one of a robot.
	class StreamCameraNode : public PipelineCameraNode {
	  public:
		static constexpr const char *kType = "camera.stream";

		explicit StreamCameraNode(std::shared_ptr<const Streams> streams) : streams_(std::move(streams)) {}

	  protected:
		std::vector<std::string> Pipeline() const override;
		std::string Explain(const std::string &errors) const override;
		double Patience() const override { return 20; } // a stream can begin with seconds that make no picture yet

	  private:
		const std::shared_ptr<const Streams> streams_;
	};
} // namespace bb
