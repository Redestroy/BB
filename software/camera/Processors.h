#pragma once
// The view processors for pictures (MRS spec 05). Another algorithm for the pictures is one more of these: it subscribes to
// V_IMG, and a module adds it with HeadNode::AddProcessor.
#include <map>
#include <memory>

#include "bb/Camera.h"
#include "bb/Jpeg.h"

namespace bb {
	// Keeps the pictures for whoever asks later.
	class PictureProcessor : public MRS::Environment::IViewProcessor {
	  public:
		static constexpr const char *kName = "PictureStore";

		explicit PictureProcessor(std::shared_ptr<PictureStore> store) : store_(std::move(store)) {}
		std::string Name() const override { return kName; }
		std::vector<std::string> Subscriptions() const override { return {kImageView}; }
		void Process(const MRS::Environment::View &view, MRS::Environment::Worldview &, double) override {
			store_->Add(PictureOf(view));
		}
		const PictureStore &Store() const { return *store_; }

	  private:
		std::shared_ptr<PictureStore> store_;
	};

	struct MotionSettings {
		double difference = 8; // percent of full brightness by which a point has to change
		double area = 1;       // percent of the picture that has to change
		double still = 2;      // s without change that end a motion
	};

	// Light and motion, from the brightness of a small copy of each picture.
	//
	//   camera.light      percent, the mean brightness
	//   camera.motion     whether something moves; no when there are no pictures at all. Goes on through pauses shorter than
	//                     `still`
	//   camera.motion_at  when the last motion began, s
	//
	// These are of the main camera. Each camera also has its own, such as camera.camera_2.light.
	class SceneProcessor : public MRS::Environment::IViewProcessor {
	  public:
		// `main` is the name of the main camera, which may change at any time.
		SceneProcessor(MotionSettings settings, std::shared_ptr<const std::string> main)
		    : settings_(settings), main_(std::move(main)) {}
		std::string Name() const override { return "Scene"; }
		std::vector<std::string> Subscriptions() const override { return {kImageView}; }
		// All below it: the names of the cameras are not known yet when MRS asks.
		std::vector<std::string> Provides() const override { return {"camera"}; }
		void Process(const MRS::Environment::View &view, MRS::Environment::Worldview &world, double t) override;
		void Tick(MRS::Environment::Worldview &world, double t) override;

	  private:
		struct Scene {
			GreyImage last;
			double light = 0; // 0 to 255
			double seen = 0;  // s, the time of the last picture
			bool motion = false;
			double moved = 0; // s, when something moved last
		};
		bool Changed(const Scene &before, const GreyImage &now, double light) const;

		MotionSettings settings_;
		std::shared_ptr<const std::string> main_;
		std::map<std::string, Scene> scenes_;
	};
} // namespace bb
