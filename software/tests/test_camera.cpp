// Pictures as MRS views: the store, light and motion, and see with the virtual camera.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <thread>
#include <unistd.h>

#include <sys/stat.h>
#include <turbojpeg.h>

#include "Processors.h"
#include "VirtualCamera.h"
#include "bb/Agent.h"
#include "bb/Jpeg.h"
#include "bb/Modules.h"
#include "bb/Picture.h"

namespace {
	namespace fs = std::filesystem;
	using Lines = std::vector<std::string>;

	// A grey picture with a square of another brightness, whose left edge is at x.
	std::string Jpeg(int width, int height, int grey, int x = 0, int square_grey = -1) {
		std::vector<unsigned char> pixels(static_cast<std::size_t>(width * height), static_cast<unsigned char>(grey));
		if (square_grey >= 0)
			for (int row = height / 4; row < height / 2; ++row)
				for (int column = x; column < x + height / 4; ++column)
					pixels[static_cast<std::size_t>(row * width + column)] = static_cast<unsigned char>(square_grey);
		tjhandle handle = tj3Init(TJINIT_COMPRESS);
		tj3Set(handle, TJPARAM_SUBSAMP, TJSAMP_GRAY);
		tj3Set(handle, TJPARAM_QUALITY, 90);
		unsigned char *data = nullptr;
		std::size_t size = 0;
		REQUIRE(tj3Compress8(handle, pixels.data(), width, 0, height, TJPF_GRAY, &data, &size) == 0);
		std::string jpeg(reinterpret_cast<char *>(data), size);
		tj3Free(data);
		tj3Destroy(handle);
		return jpeg;
	}

	bb::Picture Of(const std::string &camera, double time, std::string data) {
		return {time, camera, 320, 240, bb::PictureFormat::JPEG, std::move(data)};
	}

	struct Folder {
		std::string path = (fs::temp_directory_path() / ("bb-camera-" + std::to_string(getpid()))).string();
		Folder() {
			fs::remove_all(path);
			fs::copy(std::string(BB_SOURCE_DIR) + "/config", path, fs::copy_options::recursive);
			setenv("BB_SCAN_ROOT", (path + "/nothing").c_str(), 1);
			setenv("BB_PHOTOS", (path + "/kept").c_str(), 1);
		}
		~Folder() { fs::remove_all(path); }
		void File(const std::string &name, const std::string &text) const {
			fs::create_directories(fs::path(path + "/" + name).parent_path());
			std::ofstream(path + "/" + name, std::ios::binary) << text;
		}
	};

	struct Fixture : Folder {
		std::unique_ptr<bb::Agent> agent;
		Lines lines;
		std::optional<bb::Result> result;

		void Begin() { agent = std::make_unique<bb::Agent>(path, bb::MakeModules()); }
		std::uint64_t Start(const std::string &line) {
			result.reset();
			lines.clear();
			return agent->Runner().Run(
			    line, bb::Source::CLI, [this](const std::string &text) { lines.push_back(text); },
			    [this](const bb::Result &r) { result = r; });
		}
		template <class F> bool Until(F done) {
			for (int i = 0; i < 1000; ++i) {
				if (done())
					return true;
				agent->Tick();
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
			return false;
		}
		bb::Result Run(const std::string &line) {
			Start(line);
			REQUIRE(Until([this] { return result.has_value(); }));
			return *result;
		}
		double Now() { return agent->Head().Platform().Time(); }
		const MRS::Environment::Worldview &World() { return agent->Head().Controller().World(); }
	};
} // namespace

TEST_CASE("a view carries a picture and comes back") {
	const MRS::Environment::View view = bb::ToView({1.5, "eye", 640, 480, bb::PictureFormat::JPEG, std::string("a\0b", 3)});
	CHECK(view.code == "V_IMG");
	const bb::Picture back = bb::PictureOf(view);
	CHECK(back.time == 1.5);
	CHECK(back.camera == "eye");
	CHECK(back.width == 640);
	CHECK(back.height == 480);
	CHECK(back.data == std::string("a\0b", 3));
	CHECK_THROWS(bb::PictureOf({"V_AUD", 0, {640, 480, 0}, "x", ""}));
	CHECK_THROWS(bb::PictureOf({"V_IMG", 0, {640, 480, 0}, "", ""}));
	CHECK_THROWS(bb::PictureOf({"V_IMG", 0, {640, 0, 0}, "x", ""}));
	CHECK_THROWS(bb::PictureOf({"V_IMG", 0, {640, 480}, "x", ""}));
	CHECK_THROWS(bb::PictureOf({"V_IMG", 0, {640, 480, 7}, "x", ""}));
}

TEST_CASE("the store keeps the last pictures of each camera") {
	bb::PictureStore store(2, 100);
	CHECK(store.Newest("a") == nullptr);
	for (int i = 0; i < 10; ++i)
		store.Add(Of("a", i * 0.5, std::string(10, static_cast<char>('0' + i))));
	store.Add(Of("b", 1, "bbb"));
	CHECK(store.Count("a") == 5); // 2.5 to 4.5
	CHECK(store.Newest("a")->time == 4.5);
	CHECK(store.At("a", 3.2)->time == 3);
	CHECK(store.At("a", 100)->time == 4.5);
	CHECK(store.At("a", 2.4) == nullptr);
	CHECK(store.Newest("b")->data == "bbb");
	CHECK(store.At("c", 1) == nullptr);

	SUBCASE("no more than its share of memory") {
		store.Add(Of("a", 4.6, std::string(85, 'x')));
		CHECK(store.Count("a") == 2);
		store.Add(Of("a", 4.7, std::string(500, 'x')));
		CHECK(store.Count("a") == 1);
		CHECK(store.Count("b") == 1);
	}
	SUBCASE("a picture that someone holds stays") {
		const auto held = store.Newest("a");
		store.Add(Of("a", 100, "new"));
		CHECK(held->data == "9999999999");
	}
}

TEST_CASE("JPEG pictures are read, and shrunk") {
	const std::string jpeg = Jpeg(640, 480, 200);
	CHECK(bb::ReadJpegSize(jpeg).width == 640);
	CHECK(bb::ReadJpegSize(jpeg).height == 480);
	const bb::GreyImage small = bb::ReadGrey(jpeg, 80);
	CHECK(small.width == 80);
	CHECK(small.height == 60);
	CHECK(small.pixels.at(0) == doctest::Approx(200).epsilon(0.02));
	CHECK(bb::ReadGrey(jpeg, 81).width == 160);
	CHECK(bb::ReadGrey(Jpeg(50, 20, 9), 80).width == 50);
	CHECK_THROWS(bb::ReadJpegSize(""));
	CHECK_THROWS(bb::ReadJpegSize("no picture at all"));
	CHECK_THROWS(bb::ReadGrey(jpeg.substr(0, 20), 80));
	CHECK_NOTHROW(bb::ReadGrey(jpeg.substr(0, jpeg.size() - 100), 80)); // damaged, but there
}

TEST_CASE("light and motion") {
	const auto main = std::make_shared<std::string>("eye");
	bb::SceneProcessor scene({}, main);
	MRS::Environment::Worldview world;
	const auto see = [&](const std::string &camera, double t, const std::string &jpeg) {
		scene.Process(bb::ToView(Of(camera, t, jpeg)), world, t);
	};
	see("eye", 0, Jpeg(640, 480, 51));
	CHECK(*world.Scalar("camera.light", 0) == doctest::Approx(20).epsilon(0.05));
	CHECK(*world.Scalar("camera.eye.light", 0) == doctest::Approx(20).epsilon(0.05));
	CHECK_FALSE(*world.Bool("camera.motion", 0));

	SUBCASE("something moves, and stops") {
		see("eye", 1, Jpeg(640, 480, 51, 100, 200));
		CHECK(*world.Bool("camera.motion", 1));
		CHECK(*world.Scalar("camera.motion_at", 1) == 1);
		see("eye", 2, Jpeg(640, 480, 51, 300, 200));
		CHECK(*world.Scalar("camera.motion_at", 2) == 1); // still the same motion
		see("eye", 3, Jpeg(640, 480, 51, 300, 200));
		CHECK(*world.Bool("camera.motion", 3));
		see("eye", 4, Jpeg(640, 480, 51, 300, 200));
		CHECK_FALSE(*world.Bool("camera.motion", 4));
		see("eye", 5, Jpeg(640, 480, 51));
		CHECK(*world.Scalar("camera.motion_at", 5) == 5);
		scene.Tick(world, 7);
		CHECK(*world.Bool("camera.motion", 7));
		scene.Tick(world, 9); // no pictures any more
		CHECK_FALSE(*world.Bool("camera.motion", 9));
		CHECK_FALSE(*world.Bool("camera.eye.motion", 9));
		CHECK_FALSE(world.Scalar("camera.light", 9).has_value());
	}
	SUBCASE("a light that is turned on is no motion") {
		see("eye", 1, Jpeg(640, 480, 180));
		CHECK_FALSE(*world.Bool("camera.motion", 1));
		CHECK(*world.Scalar("camera.light", 1) > 65);
	}
	SUBCASE("something small, a long gap and another size are none") {
		see("eye", 1, Jpeg(640, 480, 51, 100, 60));
		see("eye", 20, Jpeg(640, 480, 51, 300, 255));
		see("eye", 21, Jpeg(640, 240, 51));
		CHECK_FALSE(world.Has("camera.motion_at"));
	}
	SUBCASE("another camera has fields of its own") {
		see("back", 1, Jpeg(640, 480, 200));
		see("back", 2, Jpeg(640, 480, 200, 100, 0));
		CHECK(*world.Bool("camera.back.motion", 2));
		CHECK_FALSE(*world.Bool("camera.motion", 2));
		CHECK_FALSE(*world.Bool("camera.eye.motion", 2));
		*main = "back";
		see("back", 2.5, Jpeg(640, 480, 200, 100, 0));
		CHECK(*world.Bool("camera.motion", 2.5));
	}
	SUBCASE("a broken picture says nothing") {
		see("eye", 1, "broken");
		CHECK(*world.Scalar("camera.light", 1) == doctest::Approx(20).epsilon(0.05));
	}
}

TEST_CASE_FIXTURE(Fixture, "see shows files to the virtual camera") {
	File("show/1.jpg", Jpeg(320, 240, 100));
	File("show/2.JPG", Jpeg(320, 240, 100));
	File("show/3.jpeg", Jpeg(320, 240, 100, 50, 250));
	File("show/notes.txt", "not a picture");
	File("camera.local.conf", "[virtual]\nrate = 10\n");
	Begin();
	CHECK(Run("camera").ok);
	CHECK(lines == Lines{"virtual_camera  main  no picture yet"});
	const double before = Now();
	CHECK(Run("see show").ok);
	CHECK(lines == Lines{"motion at 0.2 s"});
	CHECK(Now() - before >= 0.2); // at normal speed
	const bb::PictureStore &store = bb::RecentPictures(agent->Head());
	CHECK(store.Count("virtual_camera") == 3);
	CHECK(store.Newest("virtual_camera")->width == 320);
	CHECK(Run("camera").ok);
	CHECK(lines == Lines{"virtual_camera  main  320x240, light 42 %, motion"});

	agent->Head().Rebuild(agent->Head().Definition());
	CHECK(bb::RecentPictures(agent->Head()).Count("virtual_camera") == 3);

	CHECK(Run("see show/1.jpg").ok);
	CHECK(bb::RecentPictures(agent->Head()).Count("virtual_camera") == 4);
}

TEST_CASE_FIXTURE(Fixture, "several cameras") {
	File("a.jpg", Jpeg(320, 240, 50));
	File("b.jpg", Jpeg(160, 120, 200));
	File("bb.mrsd", "@: MRS 0.1/\nD: D_H bb head.default 3 robot_type bb role head id 1 D_1/\n"
	                "D_1: D_X jetson group.default 0 D_1..3/\nD_1: D_A commands commands.bb 0/\n"
	                "D_2: D_S left camera.file 0/\nD_3: D_S right camera.file 0/\n");
	SUBCASE("the last one that was used is the main one") {
		Begin();
		REQUIRE(Run("see a.jpg").ok);
		REQUIRE(Run("see --on right b.jpg").ok);
		CHECK(Run("camera").ok);
		CHECK(lines == Lines{"left  320x240, light 20 %, no motion", "right  main  160x120, light 78 %, no motion"});
		CHECK(*World().Scalar("camera.light", Now()) > 70);
		CHECK(*World().Scalar("camera.left.light", Now()) < 30);
	}
	SUBCASE("unless camera.conf names it") {
		File("camera.local.conf", "[camera]\nmain = left\n");
		Begin();
		REQUIRE(Run("see --on right b.jpg").ok);
		CHECK_FALSE(World().Has("camera.light"));
		CHECK(World().Has("camera.right.light"));
	}
	SUBCASE("a name that is not there") {
		File("camera.local.conf", "[camera]\nmain = top\n");
		Begin();
		CHECK(Run("camera").message == "camera.conf names the camera 'top', which BB cannot use");
		CHECK(Run("see --on top a.jpg").message == "no virtual camera 'top'");
	}
}

TEST_CASE_FIXTURE(Fixture, "see says what is wrong, and can be cancelled") {
	File("text.jpg", "no picture");
	fs::create_directories(path + "/empty");
	for (int i = 100; i < 200; ++i)
		File("long/" + std::to_string(i) + ".jpg", Jpeg(80, 60, i));
	File("broken/1.jpg", Jpeg(80, 60, 1));
	File("broken/2.jpg", "no picture");
	Begin();
	CHECK(Run("see").message == "usage: see [--on CAMERA] FILE");
	CHECK(Run("see none.jpg").message == "cannot read none.jpg: no such file");
	CHECK(Run("see text.jpg").message.find("cannot read text.jpg: not a JPEG picture that BB can read") == 0);
	CHECK(Run("see empty").message == "no .jpg files in the folder");
	CHECK(Run("see broken").message.find("cannot read 2.jpg") == 0);
	const std::uint64_t id = Start("see long");
	Until([i = 0]() mutable { return ++i > 5; });
	CHECK_FALSE(result.has_value());
	CHECK(Run("see long").message == "the virtual camera still sees other pictures");
	agent->Runner().Cancel(id);
	CHECK(Run("see long/100.jpg").ok);
	CHECK_FALSE(agent->State().fault.size());
}

TEST_CASE_FIXTURE(Fixture, "a task can wait for motion") {
	File("show/1.jpg", Jpeg(320, 240, 100));
	File("show/2.jpg", Jpeg(320, 240, 100, 50, 250));
	File("tasks/wait.mrst",
	     "@: MRS 0.1/\nT: T_A eye.1 1 0 C_1 C_2 A_1/ C_1: C_? ?_1/ ?_1: camera.motion T/ C_2: C_N/ A_1: A_W 0.1/\n");
	Begin();
	REQUIRE(Run("task load tasks/wait.mrst").ok);
	REQUIRE(Run("task start").ok);
	Until([i = 0]() mutable { return ++i > 10; });
	CHECK(agent->State().task.path == Lines{"eye.1", "wait_motion"});
	Start("see show");
	CHECK(Until([this] { return agent->State().task.succeeded == 1; }));
}

TEST_CASE_FIXTURE(Fixture, "a real camera is listed, though BB cannot use it yet") {
	File("nothing/sys/class/video4linux/video0/name", "vi-output, imx219 7-0010\n");
	Begin();
	CHECK(Run("camera").ok);
	CHECK(lines == Lines{"virtual_camera  main  no picture yet", "camera  BB cannot use real cameras yet"});
}

TEST_CASE_FIXTURE(Fixture, "mistakes in camera.conf") {
	const auto problem = [this](const std::string &text) -> std::string {
		File("camera.conf", text);
		try {
			Begin();
		} catch (const std::exception &e) {
			return e.what();
		}
		return "";
	};
	CHECK(problem("[store]\nseconds = 1000\n") == "camera.conf line 2: expected a number from 1 to 120");
	CHECK(problem("[motion]\nseconds = 3\n") == "camera.conf line 2: unknown setting 'seconds'");
	CHECK(problem("[eye]\n") == "camera.conf line 1: unknown section [eye]");
	CHECK(problem("# nothing\n") == "");
	fs::remove(path + "/camera.conf");
	CHECK_NOTHROW(Begin());
}

TEST_CASE("a picture in colour fits into a size") {
	const std::string jpeg = Jpeg(640, 480, 60, 320, 200);
	const auto grey = [](std::uint32_t color) { return static_cast<int>(color & 0xFF); };
	for (const auto &[width, height, wide, high] : {std::array{784, 336, 448, 336}, std::array{100, 400, 100, 75},
	                                                std::array{1000, 960, 1000, 750}, std::array{3, 1, 1, 1}}) {
		CAPTURE(width);
		const bb::ColorImage image = bb::ReadColor(jpeg, width, height);
		CHECK(image.width == wide);
		CHECK(image.height == high);
		REQUIRE(image.pixels.size() == static_cast<std::size_t>(wide * high));
		if (wide < 10)
			continue;
		const auto at = [&](double x, double y) {
			return image.pixels[static_cast<std::size_t>(static_cast<int>(y * high) * wide + static_cast<int>(x * wide))];
		};
		CHECK(std::abs(grey(at(0.1, 0.1)) - 60) < 5);
		CHECK(std::abs(grey(at(0.55, 0.35)) - 200) < 5); // in the square
		CHECK((at(0.9, 0.9) & 0xFF000000) == 0xFF000000);
	}
	CHECK_THROWS(bb::ReadColor("no picture", 10, 10));
}

TEST_CASE("the display gets the same picture") {
	std::string jpeg;
	for (int i = 0; i < 7000; ++i)
		jpeg += static_cast<char>(i * 37 % 256);
	for (const std::size_t size : {0U, 1U, 2U, 3U, 2999U, 3000U, 3001U, 7000U}) {
		CAPTURE(size);
		const bb::ShownPicture back = bb::ReadShown(bb::WriteShown({"eye", jpeg.substr(0, size)}));
		CHECK(back.caption == "eye");
		CHECK(back.jpeg == jpeg.substr(0, size));
	}
	CHECK_THROWS(bb::ReadShown({}));
	CHECK_THROWS(bb::ReadShown({"eye", "not base64"}));
}

TEST_CASE_FIXTURE(Fixture, "look gives the display a picture") {
	const std::string first = Jpeg(320, 240, 50);
	File("a.jpg", first);
	File("b.jpg", Jpeg(160, 120, 200));
	Begin();
	CHECK(Run("look").message == "no picture from virtual_camera yet");
	CHECK_FALSE(Run("look raw").ok);
	CHECK(agent->State().looks == 0);
	REQUIRE(Run("see a.jpg").ok);
	CHECK(Run("look").ok);
	CHECK(result->message == "virtual_camera");
	CHECK(agent->State().looks == 1);
	REQUIRE(Run("see b.jpg").ok); // the display may ask later
	const int activity = agent->State().activity.count;
	REQUIRE(Run("look raw").ok);
	CHECK(agent->State().activity.count == activity);
	const bb::ShownPicture shown = bb::ReadShown(lines);
	CHECK(shown.jpeg == first);
	CHECK(shown.caption.find("virtual_camera  ") == 0);
	CHECK(Run("look --on virtual_camera").ok);
	CHECK(agent->State().looks == 2);
	CHECK(bb::ReadStatus(bb::WriteStatus(agent->State())).looks == 2);
	CHECK(Run("look --on top").message == "no camera 'top' that BB can use; 'camera' lists them");
	CHECK(Run("look here").message == "usage: look [--on CAMERA]");

	bb::Request request{"look raw", bb::Source::CLI};
	request.network = true;
	result.reset();
	agent->Runner().Run(request, [](const std::string &) {}, [this](const bb::Result &r) { result = r; });
	CHECK(result->message == "not for commands from the network");
}

TEST_CASE_FIXTURE(Fixture, "photo saves a picture, and never replaces one") {
	const std::string jpeg = Jpeg(320, 240, 50);
	File("a.jpg", jpeg);
	File("camera.local.conf", "[photo]\nkeep_free = 0\n");
	Begin();
	const auto read = [this](const std::string &name) {
		std::ifstream in(path + "/" + name, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), {});
	};
	CHECK(Run("photo").message == "no picture from virtual_camera yet");
	CHECK_FALSE(fs::exists(path + "/kept"));
	REQUIRE(Run("see a.jpg").ok);
	REQUIRE(Run("photo").ok);
	REQUIRE(Run("snap").ok);
	CHECK(std::distance(fs::directory_iterator(path + "/kept"), {}) == 2);
	for (const auto &file : fs::directory_iterator(path + "/kept"))
		CHECK(fs::file_size(file) == jpeg.size());
	struct stat info;
	REQUIRE(stat((path + "/kept").c_str(), &info) == 0);
	CHECK((info.st_mode & 0777) == 0700);

	CHECK(Run("photo desk").message == "saved photos/desk.jpg");
	CHECK(read("kept/desk.jpg") == jpeg);
	File("kept/desk.jpg", "mine");
	CHECK(Run("photo desk.jpg").message.find("File exists") != std::string::npos);
	CHECK(read("kept/desk.jpg") == "mine");
	CHECK(Run("snap photos/two.JPG").message == "saved photos/two.JPG");
	CHECK(Run("see photos/two.JPG").ok);
	fs::create_directories(path + "/else");
	CHECK(Run("photo " + path + "/else/x").message == "saved " + path + "/else/x.jpg");
	CHECK(Run("photo none/x").message.find("No such file or directory") != std::string::npos);
	CHECK(Run("photo x.conf").message == "photos are .jpg files, not .conf");
	CHECK(Run("photo .x").message == "'.x' is no name for a photo");
	CHECK(Run("photo a b").message == "usage: photo [--on CAMERA] [FILE]");

	const auto network = [this](const std::string &line) {
		bb::Request request{line, bb::Source::CLI};
		request.network = true;
		result.reset();
		agent->Runner().Run(request, [](const std::string &) {}, [this](const bb::Result &r) { result = r; });
		return *result;
	};
	CHECK(network("photo remote").ok);
	CHECK(network("photo photos/remote_2").ok);
	for (const std::string &bad : {path + "/else/y", std::string("../y"), std::string("photos/../y"), std::string("..")}) {
		CAPTURE(bad);
		CHECK_FALSE(network("photo " + bad).ok);
	}
	CHECK_FALSE(fs::exists(path + "/y.jpg"));
	fs::create_symlink(path + "/target.jpg", path + "/kept/link.jpg");
	CHECK_FALSE(network("photo link").ok);
	CHECK_FALSE(fs::exists(path + "/target.jpg"));
}

TEST_CASE_FIXTURE(Fixture, "photo leaves room on the disk") {
	File("a.jpg", Jpeg(320, 240, 50));
	File("camera.local.conf", "[photo]\nkeep_free = 1000000\n");
	Begin();
	REQUIRE(Run("see a.jpg").ok);
	CHECK(Run("photo x").message == "no photo saved: less than 1000000 MB would stay free on the disk");
	CHECK_FALSE(fs::exists(path + "/kept/x.jpg"));
}
