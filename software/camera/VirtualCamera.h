#pragma once
// A camera that sees files, so that everything behind the camera can be tried without one.
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "bb/Camera.h"

namespace bb {
	// What the virtual cameras see, by the name of the camera. It outlives the nodes, which are new after each rebuild of the
	// tree.
	class Slides {
	  public:
		// The JPEG files to show, in this order, `rate` a second.
		void Start(const std::string &camera, std::vector<std::string> files, double rate);
		void Stop(const std::string &camera) { shows_.erase(camera); }
		bool Showing(const std::string &camera) const { return shows_.count(camera) > 0; }
		// What went wrong in the last show, or empty. A file that cannot be read ends the show.
		std::string Problem(const std::string &camera) const;

		// The picture that is due at time t. When BB is late, it leaves some out, as a camera would, but never the last one.
		std::optional<Picture> Next(const std::string &camera, double t);

	  private:
		struct Show {
			std::vector<std::string> files;
			double rate = 1;
			std::optional<double> start;
			std::size_t next = 0;
		};
		std::map<std::string, Show> shows_;
		std::map<std::string, std::string> problems_;
	};

	// Whether it ends in .jpg or .jpeg.
	bool IsJpegName(const std::string &name);
	// The JPEG file itself, or those in a folder by name. Throws std::runtime_error when there are none.
	std::vector<std::string> FindPictures(const std::string &path);
	// Throws std::runtime_error for a file that is no JPEG picture.
	Picture ReadPicture(const std::string &file);

	class VirtualCameraNode : public CameraNode {
	  public:
		static constexpr const char *kType = "camera.file"; // in bb.mrsd

		explicit VirtualCameraNode(std::shared_ptr<Slides> slides) : slides_(std::move(slides)) {}
		void Sample(double t, std::vector<MRS::Environment::View> &out) override {
			if (auto picture = slides_->Next(LocalName(), t))
				out.push_back(ToView(std::move(*picture)));
		}
		std::string Unused() const override { return slides_->Showing(LocalName()) ? "" : "sees the files of 'see'"; }

	  private:
		std::shared_ptr<Slides> slides_;
	};
} // namespace bb
