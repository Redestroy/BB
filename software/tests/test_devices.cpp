// The port scan and the device tree, with a made-up /sys and /proc.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <unistd.h>

#include "bb/Agent.h"
#include "bb/Devices.h"
#include "bb/Modules.h"

namespace {
	namespace fs = std::filesystem;
	using Lines = std::vector<std::string>;

	// A computer with nothing connected, in a folder of its own.
	struct Computer {
		fs::path root = fs::temp_directory_path() / ("bb-devices-" + std::to_string(getpid()));
		fs::path config = root / "config";

		Computer() {
			fs::remove_all(root);
			fs::create_directories(root);
			fs::copy(std::string(BB_SOURCE_DIR) + "/config", config, fs::copy_options::recursive);
			File("config/ports.txt", "J4 HDMI internal HDMI-A-1\nJ5 CSI unused csi-0\n"); // not the ports of BB's own board
			setenv("BB_SCAN_ROOT", root.c_str(), 1);
			setenv("HOME", "/home/bb", 1);
			Usb("usb1", "1d6b", "0002", "Root hub", "09");
		}
		~Computer() { fs::remove_all(root); }

		void File(const std::string &path, const std::string &text) {
			fs::create_directories((root / path).parent_path());
			std::ofstream(root / path, std::ios::binary) << text;
		}
		void Usb(const std::string &address, const std::string &vendor, const std::string &product, const std::string &name,
		         const std::string &device_class = "00") {
			const std::string folder = "sys/bus/usb/devices/" + address + "/";
			File(folder + "idVendor", vendor + "\n");
			File(folder + "idProduct", product + "\n");
			File(folder + "bDeviceClass", device_class + "\n");
			File(folder + "serial", "SECRET\n");
			if (!name.empty())
				File(folder + "product", name + "\n");
		}
		// Returns the interface's folder.
		std::string Interface(const std::string &address, int number, const std::string &kind, const std::string &sub,
		                      const std::string &protocol) {
			const std::string folder = "sys/bus/usb/devices/" + address + "/" + address + ":1." + std::to_string(number) + "/";
			File(folder + "bInterfaceClass", kind + "\n");
			File(folder + "bInterfaceSubClass", sub + "\n");
			File(folder + "bInterfaceProtocol", protocol + "\n");
			return folder;
		}
		void Keyboard(const std::string &address) {
			Usb(address, "046d", "c31c", "USB Keyboard");
			Interface(address, 0, "03", "01", "01");
			Interface(address, 1, "03", "00", "00");
		}
		void UsbSound(const std::string &address, int card, bool speaker, bool microphone) {
			Usb(address, "0d8c", "0014", "USB Sound");
			const std::string name = "card" + std::to_string(card);
			File(Interface(address, 0, "01", "01", "00") + "sound/" + name + "/number", "\n");
			File("proc/asound/" + name + "/id", "Device" + std::to_string(card) + "\n");
			if (speaker)
				File("proc/asound/" + name + "/pcm0p/info", "");
			if (microphone)
				File("proc/asound/" + name + "/pcm0c/info", "");
		}
		void Hdmi(bool sound = false) {
			std::string edid(128, '\0');
			edid.replace(72, 18, std::string("\0\0\0\xFC\0Test Screen\n ", 18));
			File("sys/class/drm/card0-HDMI-A-1/status", "connected\n");
			File("sys/class/drm/card0-HDMI-A-1/modes", "1920x1080\n1280x720\n");
			File("sys/class/drm/card0-HDMI-A-1/edid", edid);
			File("proc/asound/card0/id", "tegrahda\n");
			File("proc/asound/card0/pcm3p/info", "");
			File("proc/asound/card0/eld#0.3", std::string("monitor_present\t\t1\nsad_count\t\t") + (sound ? "1" : "0") + "\n");
		}
		void Unplug(const std::string &address) { fs::remove_all(root / "sys/bus/usb/devices" / address); }
	};

	struct Fixture : Computer {
		std::unique_ptr<bb::Agent> agent;

		void Start() { agent = std::make_unique<bb::Agent>(config.string(), bb::MakeModules()); }
		bb::Result Run(const std::string &line, Lines *lines = nullptr) {
			std::optional<bb::Result> result;
			agent->Runner().Run(
			    line, bb::Source::CLI,
			    [&](const std::string &text) {
				    if (lines)
					    lines->push_back(text);
			    },
			    [&](const bb::Result &r) { result = r; });
			REQUIRE(result.has_value());
			return *result;
		}
		std::string Tree() {
			Lines lines;
			CHECK(Run("tree", &lines).ok);
			return "\n" +
			       std::accumulate(lines.begin(), lines.end(), std::string(), [](auto a, auto &b) { return a + b + "\n"; });
		}
		const bb::DeviceStatus &Device(const std::string &name) {
			for (const bb::DeviceStatus &d : agent->State().devices)
				if (d.name == name)
					return d;
			FAIL("no device " << name);
			throw 0;
		}
	};
} // namespace

TEST_CASE_FIXTURE(Fixture, "with nothing connected, the tree has the fixed parts") {
	Start();
	CHECK(Tree() == R"(
bb
  jetson
    commands            (virtual)
    virtual_microphone  (virtual)
    virtual_camera      (virtual)
    disk                (virtual)
    memory              (virtual)
    display             J4 HDMI: nothing connected (virtual)
)");
	const bb::DeviceStatus &display = Device("display");
	CHECK(display.depth == 2);
	CHECK(display.type == "display");
	CHECK(display.is_virtual);
	CHECK_FALSE(display.external);
	CHECK_FALSE(display.available);
	CHECK(Run("scan").message == "no changes");
	CHECK_FALSE(Run("scan now").ok);
	CHECK_FALSE(Run("tree now").ok);
}

TEST_CASE_FIXTURE(Fixture, "devices are found on every kind of port") {
	Hdmi();
	File("sys/class/video4linux/video0/name", "vi-output, imx219 7-0010\n");
	File("sys/class/video4linux/video1/name", "some codec\n");
	Usb("1-2", "05e3", "0610", "Hub", "09");
	Keyboard("1-2.10");
	Usb("1-2.9", "1a86", "7523", "");
	File(Interface("1-2.9", 0, "ff", "01", "02") + "ttyUSB0/x", "");
	Usb("1-3", "046d", "0825", "Webcam");
	File(Interface("1-3", 0, "0e", "01", "00") + "video4linux/video2/name", "Webcam\n");
	Interface("1-3", 1, "0e", "02", "00");
	File(Interface("1-3", 2, "01", "01", "00") + "sound/card2/number", "\n");
	File("proc/asound/card2/pcm0c/info", "");
	Usb("1-4", "1d50", "606f", "CAN adapter");
	File(Interface("1-4", 0, "ff", "ff", "ff") + "net/can0/type", "280\n");
	Usb("1-5", "dead", "beef", "Thing \"\\\n");
	Usb("1-10", "0781", "5567", "Stick");
	Interface("1-10", 0, "08", "06", "50");
	Usb("2-2", "05e3", "0620", "Hub", "09"); // the unused fast half of the hub
	File("sys/bus/usb/devices/2-2/speed", "5000\n");
	Start();
	CHECK(Tree() == R"(
bb
  jetson
    commands            (virtual)
    virtual_microphone  (virtual)
    virtual_camera      (virtual)
    disk                (virtual)
    memory              (virtual)
    display             J4 HDMI, Test Screen, 1920x1080, default (virtual)
  external
    camera              J5 CSI, imx219 7-0010, video0
    hub                 USB 1-2, Hub
      serial            USB 1-2.9, 1a86:7523, ttyUSB0
      keyboard          USB 1-2.10, USB Keyboard
    device              USB 1-3, Webcam
      camera_2          USB 1-3, video2
      microphone        USB 1-3, hw:2,0
    can                 USB 1-4, CAN adapter, can0
    unknown             USB 1-5, Thing "\ [dead:beef]
    storage             USB 1-10, Stick
)");
	CHECK(agent->Head().Robot().faults.empty());
	CHECK(agent->Head().Definition().find("SECRET") == std::string::npos);
	const bb::DeviceStatus &keyboard = Device("keyboard");
	CHECK(keyboard.external);
	CHECK_FALSE(keyboard.is_virtual);
	CHECK(keyboard.available);
}

TEST_CASE_FIXTURE(Fixture, "an internal USB port puts its devices inside BB") {
	File("config/ports.txt", "J9 USB internal 1-1 2-1 # two names\nJ10 USB external 1-2\n");
	Usb("1-1", "05e3", "0610", "Hub", "09");
	Keyboard("1-1.4");
	Keyboard("1-2");
	Start();
	CHECK(Tree() == R"(
bb
  jetson
    commands            (virtual)
    virtual_microphone  (virtual)
    virtual_camera      (virtual)
    disk                (virtual)
    memory              (virtual)
    hub                 J9 USB 1-1, Hub (virtual)
      keyboard          J9 USB 1-1.4, USB Keyboard (virtual)
  external
    keyboard_2          J10 USB 1-2, USB Keyboard
)");
}

TEST_CASE_FIXTURE(Fixture, "connectors on a hub of the board are told apart") {
	File("config/ports.txt", "HUB USB internal 1-3\nJ10a USB internal 1-3.1\nJ10b USB external 1-3.2\n");
	Usb("1-3", "1a40", "0801", "Hub", "09");
	Keyboard("1-3.1");
	Usb("1-3.2", "05e3", "0610", "Hub", "09");
	Keyboard("1-3.2.4");
	Start();
	CHECK(Tree() == R"(
bb
  jetson
    commands            (virtual)
    virtual_microphone  (virtual)
    virtual_camera      (virtual)
    disk                (virtual)
    memory              (virtual)
    hub                 HUB USB 1-3, Hub (virtual)
      keyboard          J10a USB 1-3.1, USB Keyboard (virtual)
  external
    hub_2               J10b USB 1-3.2, Hub
      keyboard_2        J10b USB 1-3.2.4, USB Keyboard
)");
}

TEST_CASE_FIXTURE(Fixture, "scan reports and applies what changed") {
	Keyboard("1-2");
	Start();
	Unplug("1-2");
	Usb("1-3", "dead", "beef", "Thing");
	Lines lines;
	CHECK(Run("scan", &lines).message == "2 changes");
	CHECK(lines == Lines{"- keyboard, USB 1-2, USB Keyboard", "+ unknown, USB 1-3, Thing [dead:beef]"});
	CHECK(agent->State().devices.back().name == "unknown");
	Hdmi();
	CHECK(Run("scan").message == "1 change");
	CHECK(Device("display").available);
	CHECK(Run("scan").message == "no changes");
}

TEST_CASE_FIXTURE(Fixture, "a scan during a task set changes the tree when the set is done") {
	const std::string task = " 1 0 C_1 C_2 A_1 A_2/ C_1: C_N/ C_2: C_N/ A_1: A_W 0.05/ A_2: A_N/\n";
	File("config/tasks/two.mrst", "@: MRS 0.1/\nT: T_A op.1" + task + "T: T_A op.2" + task);
	Start();
	REQUIRE(Run("task load tasks/two.mrst").ok);
	REQUIRE(Run("task start").ok);
	agent->Tick();
	Keyboard("1-2");
	const std::size_t before = agent->State().devices.size();
	CHECK(Run("scan").message == "1 change; the tree is updated when no task is active");
	const bb::TaskStatus &tasks = agent->State().task;
	while (tasks.state != bb::TaskState::STOPPED) { // also between the two tasks
		CHECK(agent->State().devices.size() == before);
		agent->Tick();
	}
	agent->Tick();
	CHECK(agent->State().devices.size() == before + 2);
	CHECK(agent->State().devices.back().name == "keyboard"); // under `external`
	CHECK(tasks.succeeded == 2);
	CHECK(agent->State().fault.empty());
}

TEST_CASE_FIXTURE(Fixture, "every speaker is an actuator, and the system's default one is marked") {
	Hdmi(true);
	UsbSound("1-2", 1, true, true);
	SUBCASE("the first card without any settings") {
		Start();
		CHECK(bb::FindDevice<bb::SpeakerNode>(agent->Head()).LocalName() == "speaker");
		CHECK(Device("speaker").detail == "J4 HDMI, hw:0,3, default");
		CHECK(Device("speaker_2").detail == "USB 1-2, hw:1,0");
		CHECK(bb::FindDevice<bb::SpeakerNode>(agent->Head(), "speaker_2").AlsaDevice() == "plughw:1,0");
	}
	const std::string by_number = "# defaults.pcm.card 0\ndefaults.pcm.card 1\n";
	const std::string by_name = "pcm.!default {\n  type plug\n  slave.pcm \"hw:Device1,0\"\n}\n";
	const std::string by_block = "pcm.!default {\n type hw\n card 1\n}\n";
	for (const std::string &text : {by_number, by_name, by_block})
		for (const std::string file : {"etc/asound.conf", "home/bb/.asoundrc"}) {
			SUBCASE((file + text).c_str()) {
				File(file, text);
				Start();
				auto &speaker = bb::FindDevice<bb::SpeakerNode>(agent->Head());
				CHECK(speaker.LocalName() == "speaker_2");
				CHECK(speaker.AlsaDevice() == "default");
				CHECK(Device("microphone").detail == "USB 1-2, hw:1,0, default");
			}
		}
}

TEST_CASE_FIXTURE(Fixture, "a display without sound is not a speaker") {
	Hdmi();
	UsbSound("1-2", 1, true, false);
	Start();
	CHECK(Device("speaker").detail == "USB 1-2, USB Sound, hw:1,0");
	CHECK_THROWS_WITH(bb::FindDevice<bb::SpeakerNode>(agent->Head()), "no default speaker; there is speaker");
	CHECK_THROWS_WITH(bb::FindDevice<bb::SpeakerNode>(agent->Head(), "horn"), "no speaker 'horn'; there is speaker");
}

TEST_CASE_FIXTURE(Fixture, "text goes to the display node") {
	Start();
	CHECK_THROWS_WITH(bb::FindDevice<bb::SpeakerNode>(agent->Head()), "no speaker found");
	CHECK_THROWS_WITH(bb::FindDevice<bb::DisplayNode>(agent->Head()), "display 'display' is not connected");
	Hdmi();
	CHECK(Run("scan").ok);
	auto &display = bb::FindDevice<bb::PixelDisplayNode>(agent->Head());
	CHECK(display.Kind() == MRS::Device::NodeKind::Actuator);
	CHECK(display.Width() == 1920);
	CHECK(display.Height() == 1080);
	display.ShowText("hello\nthere");
	CHECK(agent->State().message == "hello\nthere");
}

TEST_CASE_FIXTURE(Fixture, "NVIDIA's display driver reports HDMI through a switch") {
	SUBCASE("switch") {
		File("sys/class/switch/hdmi/state", "1\n");
	}
	SUBCASE("extcon") {
		File("sys/class/extcon/disp-state/state", "DP=0\nHDMI=1\n");
	}
	Start();
	CHECK(Device("display").available);
	CHECK(Device("display").detail == "J4 HDMI, default");
	File("sys/class/graphics/fb0/modes", "D:1920x1080p-60\nU:720x400p-70\n");
	File("proc/asound/card0/eld#0.3", "monitor_present\t\t1\nmonitor_name\t\tTest Screen\nsad_count\t\t0\n");
	CHECK(Run("scan").ok);
	CHECK(Device("display").detail == "J4 HDMI, Test Screen, 1920x1080, default");
}

TEST_CASE_FIXTURE(Fixture, "a mistake in the configuration is reported") {
	SUBCASE("status") {
		File("config/ports.txt", "\nJ4 HDMI inside HDMI-A-1\n");
	}
	SUBCASE("type") {
		File("config/ports.txt", "\nJ4 VGA internal VGA-1\n");
	}
	SUBCASE("address") {
		File("config/ports.txt", "\nJ4 HDMI internal\n");
	}
	CHECK_THROWS_WITH(Start(), doctest::Contains("ports.txt line 2"));
}
