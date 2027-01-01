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

#include "PipelineCamera.h"
#include "Processors.h"
#include "VirtualCamera.h"
#include "Watch.h"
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

TEST_CASE("pictures are found in a stream") {
	std::string first = Jpeg(320, 240, 50, 10, 200), second = Jpeg(64, 48, 90);
	// A small picture inside the first one, as phones and some cameras do.
	const std::string inside = std::string("\xFF\xE1") + static_cast<char>((second.size() + 2) >> 8) +
	                           static_cast<char>((second.size() + 2) & 0xFF) + second;
	first.insert(2, inside);
	const std::string stream = "rubbish\xFF" + first + std::string(7, '\0') + second + second.substr(0, 100);
	for (const std::size_t step : {std::size_t{1}, std::size_t{7}, std::size_t{4096}, stream.size()}) {
		CAPTURE(step);
		bb::JpegStream pictures;
		Lines found;
		for (std::size_t i = 0; i < stream.size(); i += step) {
			pictures.Add(stream.substr(i, step));
			while (auto next = pictures.Next())
				found.push_back(*next);
		}
		CHECK(found == Lines{first, second});
	}
	bb::JpegStream broken;
	broken.Add(std::string("\xFF\xD8\xFF\xE0\x00\x04zzno mark here", 21) + second);
	CHECK(broken.Next() == second);
}

// A webcam on USB, and a program in place of gst-launch-1.0.
struct WebcamFixture : Fixture {
	std::string path_before = std::getenv("PATH");
	explicit WebcamFixture(const std::string &script = "while :; do cat " +
	                                                   std::string("\"$BB_TEST_PICTURE\"; sleep 0.1; done")) {
		Webcam("1-2", 0);
		Program(script);
		setenv("PATH", (path + "/bin:" + path_before).c_str(), 1);
		setenv("BB_TEST_PICTURE", (path + "/webcam.jpg").c_str(), 1);
		File("webcam.jpg", Jpeg(640, 480, 128));
	}
	~WebcamFixture() { setenv("PATH", path_before.c_str(), 1); }
	void Webcam(const std::string &address, int number) {
		const std::string usb = "nothing/sys/bus/usb/devices/" + address + "/";
		File(usb + "idVendor", "046d\n");
		File(usb + "idProduct", "082d\n");
		File(usb + "bDeviceClass", "00\n");
		File(usb + address + ":1.0/bInterfaceClass", "0e\n");
		File(usb + address + ":1.0/video4linux/video" + std::to_string(number) + "/name", "x\n");
	}
	void Program(const std::string &script) {
		File("bin/gst-launch-1.0", "#!/bin/sh\nprintf '%s\\n' \"$*\" >> " + path + "/args\n" + script + "\n");
		fs::permissions(path + "/bin/gst-launch-1.0", fs::perms::owner_all);
	}
	std::string Camera() {
		Run("camera");
		return lines.empty() ? "" : lines.back();
	}
};

TEST_CASE_FIXTURE(WebcamFixture, "a webcam gives BB its pictures") {
	File("a.jpg", Jpeg(320, 240, 50));
	Begin();
	CHECK(Camera() == "camera  main  starts");
	REQUIRE(Until([this] { return Camera() == "camera  main  640x480, light 50 %, no motion"; }));
	std::string args;
	std::getline(std::ifstream(path + "/args"), args);
	CHECK(args == "-q v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480 ! videorate drop-only=true ! "
	              "image/jpeg,framerate=50/10 ! fdsink");
	CHECK(Run("look").message == "camera");
	CHECK(World().Has("camera.light"));

	// The virtual camera is the main one only while it sees something.
	REQUIRE(Run("see a.jpg").ok);
	REQUIRE(Until([this] { return Run("look").message == "camera"; }));
	CHECK(Run("look --on virtual_camera").ok);
}

TEST_CASE("a webcam that does not work") {
	SUBCASE("it is tried again") {
		WebcamFixture f(
		    "echo 'ERROR: from element /GstPipeline:pipeline0/GstV4l2Src:v4l2src0: Device is busy.\nmore' >&2; exit 1");
		f.Begin();
		CHECK(f.Until([&] { return f.Camera() == "camera  main  does not work: Device is busy."; }));
		CHECK(f.Run("photo").message == "no picture from camera yet");
		f.Program("while :; do cat \"$BB_TEST_PICTURE\"; sleep 0.1; done");
		CHECK(f.Until([&] { return f.Camera().find("light 50 %") != std::string::npos; }));
	}
	SUBCASE("it has no such pictures") {
		WebcamFixture f("echo 'streaming stopped, reason not-negotiated (-4)' >&2; exit 1");
		f.Begin();
		CHECK(f.Until([&] {
			return f.Camera() == "camera  main  does not work: it has no JPEG pictures of 640x480; [webcam] in camera.conf "
			                     "sets the size";
		}));
	}
	SUBCASE("the program is not there") {
		WebcamFixture f("echo \"env: 'gst-launch-1.0': No such file or directory\" >&2; exit 127");
		f.Begin();
		CHECK(f.Until(
		    [&] { return f.Camera() == "camera  main  does not work: env: 'gst-launch-1.0': No such file or directory"; }));
	}
}

TEST_CASE_FIXTURE(WebcamFixture, "which cameras are in use") {
	Webcam("1-3", 1);
	SUBCASE("only the first one") {
		Begin();
		CHECK(Run("camera").ok);
		CHECK(lines == Lines{"virtual_camera  no picture yet", "camera  main  starts", "camera_2  not used"});
	}
	SUBCASE("the main one") {
		File("camera.local.conf", "[camera]\nmain = camera_2\n");
		Begin();
		CHECK(Run("camera").ok);
		CHECK(lines == Lines{"virtual_camera  no picture yet", "camera  not used", "camera_2  main  starts"});
	}
	SUBCASE("two") {
		File("camera.local.conf", "[camera]\nuse = camera_2, camera\n[webcam]\nwidth = 320\nheight = 240\nrate = 2.5\n");
		Begin();
		CHECK(Run("camera").ok);
		CHECK(lines == Lines{"virtual_camera  no picture yet", "camera  main  starts", "camera_2  starts"});
		REQUIRE(Until([this] { return World().Has("camera.camera_2.light"); }));
	}
	SUBCASE("none") {
		File("camera.local.conf", "[camera]\nuse = none\n");
		Begin();
		CHECK(Run("camera").ok);
		CHECK(lines == Lines{"virtual_camera  main  no picture yet", "camera  not used", "camera_2  not used"});
		CHECK_FALSE(fs::exists(path + "/args"));
	}
}

TEST_CASE_FIXTURE(WebcamFixture, "a camera that sends a stream") {
	const std::string stream = "[stream robot_eye]\nurl = rtsp://192.0.2.20/a b\n";
	const std::string end = " ! application/x-rtp,media=video ! decodebin ! videorate drop-only=true ! "
	                        "video/x-raw(ANY),framerate=50/10 ! ";
	SUBCASE("beside a webcam, with a login") {
		File("camera.local.conf", stream + "key_file = " + path + "/key\nwidth = 320\n");
		File("key", "user: bb\npassword: a \"b\" \\c\n");
		fs::permissions(path + "/key", fs::perms(0600));
		Begin();
		REQUIRE(Until([this] { return World().Has("camera.robot_eye.light") && World().Has("camera.camera.light"); }));
		CHECK(Run("camera").ok);
		CHECK(lines == Lines{"virtual_camera  no picture yet", "camera  main  640x480, light 50 %, no motion",
		                     "robot_eye  640x480, light 50 %, no motion"});
		std::ifstream file(path + "/args");
		const std::string args(std::istreambuf_iterator<char>(file), {});
		CHECK(args.find("rtspsrc location=\"rtsp://192.0.2.20/a b\" protocols=tcp latency=200 user-id=\"bb\" "
		                "user-pw=\"a \\\"b\\\" \\\\c\"" +
		                end) != std::string::npos);
		CHECK(args.find("video/x-raw,width=320,pixel-aspect-ratio=1/1 ! jpegenc ! fdsink") != std::string::npos);
		CHECK(Run("tree").ok);
		CHECK(lines.back() == "    robot_eye           RTSP stream");
		CHECK(agent->Head().Definition().find("192.0.2") == std::string::npos);
	}
	SUBCASE("alone") {
		fs::remove_all(path + "/nothing/sys");
		File("camera.local.conf", stream);
		Program("echo 'Unauthorized (401)' >&2; exit 1");
		Begin();
		CHECK(Until([this] {
			return Camera() ==
			       "robot_eye  main  does not work: it wants a user and password; camera/README.md says where to put them";
		}));
	}
	SUBCASE("it ends") {
		fs::remove_all(path + "/nothing/sys");
		File("camera.local.conf", stream);
		Program("echo 'NvMMLiteOpen : Block : BlockType = 261' >&2; cat \"$BB_TEST_PICTURE\"; sleep 0.3");
		Begin();
		CHECK(Until([this] { return Camera() == "robot_eye  main  does not work: the stream ended"; }));
	}
	SUBCASE("the key file is not there") {
		File("camera.local.conf", stream + "key_file = /nowhere/key\n[camera]\nuse = robot_eye\n");
		Begin();
		CHECK(
		    Until([this] { return Camera().find("does not work: cannot read the key file /nowhere/key") != std::string::npos; }));
		CHECK(lines[1] == "camera  not used");
	}
}

TEST_CASE_FIXTURE(Fixture, "a camera on CSI is listed, though BB cannot use it yet") {
	File("nothing/sys/class/video4linux/video0/name", "vi-output, imx219 7-0010\n");
	Begin();
	CHECK(Run("camera").ok);
	CHECK(lines == Lines{"virtual_camera  main  no picture yet", "camera  BB can use only cameras on USB yet"});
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
	CHECK(problem("[stream a-b]\n").find("the name of a stream, tool or warning is made of") != std::string::npos);
	CHECK(problem("[stream a]\nurl = http://x\n") == "camera.conf line 2: url starts with rtsp:// or rtsps://");
	CHECK(problem("[stream a]\nurl = rtsp://u:p@x/y\n") == "camera.conf line 2: no user or password in a url; use key_file");
	CHECK(problem("[stream a]\nrate = 1\n") == "camera.conf: [stream a] has no url");
	CHECK(problem("[stream commands]\nurl = rtsp://x\n") == "the device tree has another 'commands' already");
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
	CHECK(Run("look --on").message == "usage: look [--on CAMERA] [QUESTION]");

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

TEST_CASE_FIXTURE(Fixture, "a tool gets a photo, and gives back text and a changed one") {
	File("tool.sh", "cp \"$1\" \"$2\"; ls -ld \"$(dirname \"$1\")\" | cut -c1-10; echo 'faces: 2'; echo $1 > folder");
	File("camera.local.conf", "[tool copy]\nrun = sh tool.sh {photo} {result}\nhelp = copies\n[tool words]\nrun = wc -c {photo}\n"
	                          "[tool edges]\nrun = false {photo}\n[tool slow]\nrun = sh -c \"sleep 30\" sh {photo}\ntimeout = 1\n"
	                          "[tool wrong]\nrun = sh -c \"echo no > $1\" sh {result} {photo}\n"
	                          "[tool long]\nrun = yes {photo}\n");
	File("show/1.jpg", Jpeg(320, 240, 100));
	File("kept/desk.jpg", Jpeg(64, 48, 100));
	Begin();
	CHECK(Run("investigate").ok);
	CHECK(lines[0] == "copy   copies");
	CHECK(Run("investigate copy").message == "no picture from virtual_camera yet");
	REQUIRE(Run("see show/1.jpg").ok);

	CHECK(Run("investigate copy").ok);
	CHECK(lines == Lines{"drwx------", "faces: 2"});
	CHECK(agent->State().looks == 1);
	CHECK(Run("look raw").ok);
	bb::ShownPicture shown = bb::ReadShown(lines);
	CHECK(shown.jpeg == Jpeg(320, 240, 100));
	CHECK(shown.caption.find("copy  virtual_camera  ") == 0);
	std::string photo;
	std::ifstream(path + "/folder") >> photo;
	CHECK(photo.find("/bb-tool-") != std::string::npos);
	CHECK_FALSE(fs::exists(fs::path(photo).parent_path()));

	for (const char *name : {"desk", "desk.jpg", "photos/desk.jpg"})
		CHECK(Run(std::string("investigate copy ") + name).ok);
	CHECK(Run("look raw").ok);
	CHECK(bb::ReadShown(lines).caption == "copy  desk.jpg");
	CHECK(bb::ReadShown(lines).jpeg == Jpeg(64, 48, 100));
	CHECK(Run("investigate words --on virtual_camera").ok); // no changed photo, so nothing to show
	CHECK(agent->State().looks == 4);

	CHECK(Run("investigate edges").message == "edges: false failed with exit status 1");
	CHECK(Run("investigate slow").message == "slow: sh took too long and was stopped");
	CHECK(Run("investigate wrong").message.find("wrong made no usable picture: ") == 0);
	CHECK(Run("investigate long").message == "long wrote too much and was stopped");
	CHECK(Run("investigate none").message.find("no tool 'none'") == 0);
	CHECK(Run("investigate copy nothing").message == "cannot read nothing.jpg: no such file");
	CHECK(Run("investigate copy desk more").message.find("usage: ") == 0);
	std::optional<bb::Result> network;
	agent->Runner().Run(bb::Request{"investigate copy /etc/passwd.jpg", bb::Source::NETWORK, "", false, true}, {},
	                    [&](const bb::Result &r) { network = r; });
	REQUIRE(network);
	CHECK_FALSE(network->ok);

	File("camera.local.conf", "[tool blind]\nrun = true\n");
	CHECK(Run("investigate").message == "camera.local.conf line 2: run needs {photo}, where the program finds the photo");
}

TEST_CASE("conditions in the words of a person") {
	MRS::Environment::Worldview world;
	world.SetScalar("camera.light", 40, 0);
	world.SetBool("camera.motion", true, 0);
	const auto is = [&](const std::string &text) { return bb::ReadCondition(text)->Evaluate({world, 0, 0, nullptr, {}}); };
	using MRS::Task::Truth;
	for (const char *yes : {"camera.motion", "camera.light > 39", "camera.light<=40", "camera.light = 40", "camera.light != 41",
	                        "camera.motion and camera.light >= 40", "not camera.motion or camera.light < 50"})
		CHECK_MESSAGE(is(yes) == Truth::True, yes);
	for (const char *no : {"not camera.motion", "camera.light < 40", "camera.motion and camera.light > 40"})
		CHECK_MESSAGE(is(no) == Truth::False, no);
	CHECK(is("seen.faces > 0") == Truth::Unknown);
	for (const char *wrong : {"", "and", "camera.light <", "camera.light < dark", "camera.light < 1 or", "< 10",
	                          "camera.light 10", "a and b or c", "camera..light", "not", "camera.light < 1 < 2", "camera/light"})
		CHECK_THROWS_MESSAGE(bb::ReadCondition(wrong), wrong);
}

TEST_CASE("a watch warns once each time") {
	MRS::Environment::Worldview world;
	bb::Watch watch("motion", {"camera.motion", "", "", "", 5}, std::nullopt);
	const auto at = [&](double t, bool motion) {
		world.SetBool("camera.motion", motion, t);
		return watch.Check(world, t);
	};
	CHECK_FALSE(watch.Check(world, 0)); // not known
	CHECK(at(1, true));
	CHECK_FALSE(at(2, true));
	CHECK_FALSE(at(3, false));
	CHECK_FALSE(at(4, true)); // too soon after the last one
	CHECK(at(12, true));      // but it is still true
	CHECK_FALSE(at(30, true));
	world.Erase("camera.motion"); // no pictures for a while: not a new motion
	CHECK_FALSE(watch.Check(world, 31));
	CHECK_FALSE(at(32, true));
	CHECK(watch.Describe(world, 33) == "motion  camera.motion, true now, warned 2 times, last 21 s ago");
}

TEST_CASE_FIXTURE(Fixture, "warn watches until it is stopped") {
	File("nothing/sys/class/drm/card0-HDMI-A-1/status", "connected\n");
	File("count.sh", "echo 'faces: 2'; echo 'face: left, 10 %'; echo x >> runs\n");
	File("camera.local.conf", "[tool count]\nrun = sh count.sh {photo}\n"
	                          "[warning crowd]\ncondition = seen.faces > 1\ntext = a crowd\ntool = count\nevery = 1\n");
	File("show/1.jpg", Jpeg(320, 240, 100));
	File("show/2.jpg", Jpeg(320, 240, 100, 50, 250));
	Begin();
	CHECK(Run("warn").message == "nothing is watched; camera.conf has crowd, dark, face, motion");
	CHECK(Run("warn moton").message.find("no warning 'moton'") == 0);
	CHECK(Run("warn camera.light <").message.find("a condition is") == 0);
	REQUIRE(Run("warn motion").ok);
	CHECK(Run("warn motion").message == "that is watched already");
	REQUIRE(Run("warn camera.virtual_camera.light < 20").ok);
	CHECK(agent->State().warnings == 0);

	Start("see show");
	REQUIRE(Until([this] { return agent->State().warnings == 1; }));
	CHECK(agent->State().message.substr(8) == "  something moves");
	CHECK(bb::ReadStatus(bb::WriteStatus(agent->State())).warnings == 1);
	CHECK(Run("warn").ok);
	CHECK(lines.size() == 2);
	CHECK(lines[0].find("motion  camera.motion, true now, warned 1 time, last ") == 0);
	CHECK(lines[1] == "camera.virtual_camera.light < 20, not now");

	CHECK(Run("warn stop motion").ok);
	CHECK_FALSE(Run("warn stop motion").ok);
	CHECK(Run("warn stop").ok);
	CHECK(Run("warn stop").message == "nothing is watched");

	REQUIRE(Run("warn crowd").ok); // its tool looks at the newest picture
	REQUIRE(Until([this] { return agent->State().warnings == 2; }));
	CHECK(agent->State().message.substr(8) == "  a crowd");
	CHECK(World().Scalar("seen.faces", Now()) == 2.0);
	CHECK(World().Scalar("seen.virtual_camera.faces", Now()) == 2.0);
	CHECK_FALSE(World().Has("seen.face"));
	CHECK(agent->State().looks == 0);
	REQUIRE(Run("see show/1.jpg").ok);
	REQUIRE(Until([this] { return fs::file_size(path + "/runs") >= 4; }));
	CHECK(agent->State().warnings == 2);
	CHECK(Run("warn stop").ok);
	const auto runs = fs::file_size(path + "/runs");
	Until([this, end = Now() + 2]() { return Now() > end; });
	CHECK(fs::file_size(path + "/runs") <= runs + 2);

	// It leaves the display after a while.
	for (int i = 0; i < 4 && !agent->State().message.empty(); ++i)
		Until([this] { return agent->State().message.empty(); });
	CHECK(agent->State().message.empty());

	File("camera.local.conf", "[warning x]\ncondition = a.b\ntool = none\n");
	CHECK(Run("warn x").message == "camera.conf: [warning x] names no [tool ...] of camera.conf");
}
