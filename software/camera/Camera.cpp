#include "bb/Camera.h"

#include <algorithm>
#include <stdexcept>

#include "Processors.h"

namespace bb {
	MRS::Environment::View ToView(Picture picture) {
		MRS::Environment::View view;
		view.code = kImageView;
		view.stamp = picture.time;
		view.values = {static_cast<double>(picture.width), static_cast<double>(picture.height),
		               static_cast<double>(picture.format)};
		view.text = std::move(picture.data);
		view.source = std::move(picture.camera);
		return view;
	}

	Picture PictureOf(const MRS::Environment::View &view) {
		const auto size = [&](std::size_t i) { return view.values[i] >= 1 && view.values[i] <= 65535; };
		if (view.code != kImageView || view.values.size() != 3 || !size(0) || !size(1) || view.text.empty())
			throw std::runtime_error("not a view with a picture");
		if (view.values[2] != static_cast<double>(PictureFormat::JPEG))
			throw std::runtime_error("a picture in a format that BB does not know");
		return {view.stamp,          view.source, static_cast<int>(view.values[0]), static_cast<int>(view.values[1]),
		        PictureFormat::JPEG, view.text};
	}

	void PictureStore::Add(Picture picture) {
		Recent &recent = cameras_[picture.camera];
		if (!recent.pictures.empty() && picture.time < recent.pictures.back()->time)
			recent = {}; // the clock went back, so the old times mean nothing
		recent.bytes += picture.data.size();
		recent.pictures.push_back(std::make_shared<const Picture>(std::move(picture)));
		const double oldest = recent.pictures.back()->time - seconds_;
		while (recent.pictures.size() > 1 && (recent.pictures.front()->time < oldest || recent.bytes > bytes_)) {
			recent.bytes -= recent.pictures.front()->data.size();
			recent.pictures.pop_front();
		}
	}

	PictureStore::Pointer PictureStore::Newest(const std::string &camera) const {
		const auto found = cameras_.find(camera);
		return found == cameras_.end() ? nullptr : found->second.pictures.back();
	}

	PictureStore::Pointer PictureStore::At(const std::string &camera, double time) const {
		const auto found = cameras_.find(camera);
		if (found == cameras_.end())
			return nullptr;
		const auto &pictures = found->second.pictures;
		const auto after = std::upper_bound(pictures.begin(), pictures.end(), time,
		                                    [](double t, const Pointer &picture) { return t < picture->time; });
		return after == pictures.begin() ? nullptr : *std::prev(after);
	}

	std::size_t PictureStore::Count(const std::string &camera) const {
		const auto found = cameras_.find(camera);
		return found == cameras_.end() ? 0 : found->second.pictures.size();
	}

	const PictureStore &RecentPictures(HeadNode &head) {
		if (const auto *found = dynamic_cast<PictureProcessor *>(head.Controller().Model().chain.Find(PictureProcessor::kName)))
			return found->Store();
		throw std::runtime_error("no camera that BB can use");
	}
} // namespace bb
