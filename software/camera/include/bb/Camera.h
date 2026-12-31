#pragma once
// Pictures in BB, the MRS way: a camera is a sensor whose pictures arrive as views, view processors read them, and what they
// find out goes into world fields. README.md in this folder has the whole picture.
#include <cstddef>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "bb/HeadNode.h"
#include "bb/SensorState.h"

namespace bb {
	// The code of a view with a picture. Its values are the width, the height and the format, its text is the picture itself, its
	// source the name of the camera, and its stamp the time when the picture was taken.
	inline constexpr const char *kImageView = "V_IMG";

	// How a picture is stored. Another one, such as raw pixels or a picture in the memory of the graphics processor, gets a
	// number of its own.
	enum class PictureFormat { JPEG = 0 };

	struct Picture {
		double time = 0.0;  // s, on the controller's clock
		std::string camera; // its name in the device tree
		int width = 0, height = 0;
		PictureFormat format = PictureFormat::JPEG;
		std::string data;
	};

	MRS::Environment::View ToView(Picture picture);
	// Throws std::runtime_error for a view that holds no picture in a format that BB knows.
	Picture PictureOf(const MRS::Environment::View &view);

	// Every camera, whatever is behind it: Sample adds a V_IMG view for each new picture.
	class CameraNode : public MRS::Device::Sensor, public SensorState {
	  protected:
		void OnConfigure() override { Declare(MRS::Device::Capability::ViewOf(kImageView)); }
	};

	// The last pictures of every camera. MRS world fields hold single values, so the pictures are kept here, beside them.
	class PictureStore {
	  public:
		using Pointer = std::shared_ptr<const Picture>;

		// What is kept of each camera: the last `seconds`, but no more than `bytes`. The newest picture always stays.
		PictureStore(double seconds, std::size_t bytes) : seconds_(seconds), bytes_(bytes) {}

		void Add(Picture picture);
		// The newest picture of a camera, or the one that it showed at `time`. Null when there is none.
		Pointer Newest(const std::string &camera) const;
		Pointer At(const std::string &camera, double time) const;
		// How many there are.
		std::size_t Count(const std::string &camera) const;

	  private:
		struct Recent {
			std::deque<Pointer> pictures; // by time
			std::size_t bytes = 0;
		};
		double seconds_;
		std::size_t bytes_;
		std::map<std::string, Recent> cameras_;
	};

	// The store that the cameras fill. Throws std::runtime_error when the tree has no camera that BB can use.
	// A rebuild of the tree keeps the pictures, but do not keep the reference.
	const PictureStore &RecentPictures(HeadNode &head);
} // namespace bb
