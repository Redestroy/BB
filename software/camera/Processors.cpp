#include "Processors.h"

#include <cmath>
#include <numeric>
#include <stdexcept>

namespace bb {
	namespace {
		constexpr int kWidth = 80; // pixels: enough to see that something moves, and few enough to hide the noise of the camera
		// s without a new picture after which the last one means nothing. What changed since then need not be a motion either: a
		// camera that starts again can see the same thing in another brightness.
		constexpr double kFresh = 3;
	} // namespace

	// The whole picture gets brighter or darker with the light, so only what differs from that counts.
	bool SceneProcessor::Changed(const Scene &before, const GreyImage &now, double light) const {
		const double shift = light - before.light, least = settings_.difference / 100 * 255;
		std::size_t changed = 0;
		for (std::size_t i = 0; i < now.pixels.size(); ++i)
			changed += std::abs(now.pixels[i] - before.last.pixels[i] - shift) >= least;
		return static_cast<double>(changed) >= settings_.area / 100 * static_cast<double>(now.pixels.size());
	}

	void SceneProcessor::Process(const MRS::Environment::View &view, MRS::Environment::Worldview &world, double) {
		// From the view itself: a copy of the whole picture is not needed.
		GreyImage image;
		try {
			image = ReadGrey(view.text, kWidth);
		} catch (const std::exception &) {
			return; // one broken picture says nothing, and must not keep the other views from their processors
		}
		const double light =
		    std::accumulate(image.pixels.begin(), image.pixels.end(), 0.0) / static_cast<double>(image.pixels.size());
		const double t = view.stamp;
		Scene &scene = scenes_[view.source];
		const bool comparable =
		    image.width == scene.last.width && image.height == scene.last.height && t >= scene.seen && t - scene.seen <= kFresh;
		bool began = false;
		if (!comparable)
			scene.motion = false;
		else if (Changed(scene, image, light)) {
			began = !scene.motion;
			scene.motion = true;
			scene.moved = t;
		} else if (t - scene.moved >= settings_.still)
			scene.motion = false;
		scene.last = std::move(image);
		scene.light = light;
		scene.seen = t;

		const auto write = [&](const std::string &path) {
			world.SetMaxAge(path + ".light", kFresh);
			world.SetScalar(path + ".light", light / 255 * 100, t, Name());
			world.SetBool(path + ".motion", scene.motion, t, Name());
			if (began)
				world.SetScalar(path + ".motion_at", t, t, Name());
		};
		write("camera." + view.source);
		if (view.source == *main_)
			write("camera");
	}

	// Without pictures no view comes. Nothing is seen to move then, which is not the same as not knowing: a condition can wait
	// for it.
	void SceneProcessor::Tick(MRS::Environment::Worldview &world, double t) {
		bool main_sees = false;
		for (auto &[camera, scene] : scenes_) {
			if (t - scene.seen <= kFresh) {
				main_sees |= camera == *main_;
				continue;
			}
			scene.motion = false;
			world.SetBool("camera." + camera + ".motion", false, t, Name());
		}
		if (!main_sees)
			world.SetBool("camera.motion", false, t, Name());
	}
} // namespace bb
