#include "VirtualCamera.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "bb/Jpeg.h"

namespace bb {
	namespace {
		namespace fs = std::filesystem;
		constexpr std::uintmax_t kMostBytes = 20'000'000;
	} // namespace

	bool IsJpegName(const std::string &name) {
		std::string ending = fs::path(name).extension().string();
		std::transform(ending.begin(), ending.end(), ending.begin(),
		               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return ending == ".jpg" || ending == ".jpeg";
	}

	std::vector<std::string> FindPictures(const std::string &path) {
		std::error_code error;
		const std::string name = fs::path(path).filename().string();
		if (!fs::is_directory(path, error)) {
			if (!fs::exists(path, error))
				throw std::runtime_error("cannot read " + name + ": no such file");
			return {path};
		}
		std::vector<std::string> files;
		for (fs::directory_iterator at(path, error), end; !error && at != end; at.increment(error)) {
			std::error_code gone;
			if (at->is_regular_file(gone) && IsJpegName(at->path().string()))
				files.push_back(at->path().string());
		}
		if (error)
			throw std::runtime_error("cannot read the folder: " + error.message());
		if (files.empty())
			throw std::runtime_error("no .jpg files in the folder");
		std::sort(files.begin(), files.end());
		return files;
	}

	Picture ReadPicture(const std::string &file) {
		const std::string problem = "cannot read " + fs::path(file).filename().string() + ": ";
		std::error_code error;
		if (!fs::is_regular_file(file, error)) // a pipe would block BB
			throw std::runtime_error(problem + "no such file");
		const std::uintmax_t bytes = fs::file_size(file, error);
		if (error || bytes > kMostBytes)
			throw std::runtime_error(problem + (error ? error.message() : "larger than 20 MB"));
		Picture picture;
		picture.data.resize(static_cast<std::size_t>(bytes));
		std::ifstream in(file, std::ios::binary);
		if (!in.read(picture.data.data(), static_cast<std::streamsize>(bytes)))
			throw std::runtime_error(problem + "no permission, or it changed");
		try {
			const JpegSize size = ReadJpegSize(picture.data);
			picture.width = size.width;
			picture.height = size.height;
		} catch (const std::exception &e) {
			throw std::runtime_error(problem + e.what());
		}
		return picture;
	}

	void Slides::Start(const std::string &camera, std::vector<std::string> files, double rate) {
		problems_.erase(camera);
		shows_[camera] = {std::move(files), rate, {}, 0};
	}

	std::string Slides::Problem(const std::string &camera) const {
		const auto found = problems_.find(camera);
		return found == problems_.end() ? std::string() : found->second;
	}

	std::optional<Picture> Slides::Next(const std::string &camera, double t) {
		const auto found = shows_.find(camera);
		if (found == shows_.end())
			return std::nullopt;
		Show &show = found->second;
		if (!show.start)
			show.start = t;
		const std::size_t due =
		    std::min(static_cast<std::size_t>(std::max(0.0, t - *show.start) * show.rate), show.files.size() - 1);
		if (due < show.next)
			return std::nullopt;
		show.next = due + 1;
		std::optional<Picture> picture;
		try {
			picture = ReadPicture(show.files[due]);
			picture->time = t;
			picture->camera = camera;
		} catch (const std::exception &e) {
			problems_[camera] = e.what();
			shows_.erase(found);
			return std::nullopt;
		}
		if (show.next == show.files.size())
			shows_.erase(found);
		return picture;
	}
} // namespace bb
