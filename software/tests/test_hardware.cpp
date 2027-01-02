// What BB can act with, store on and communicate over: the commands actuators, storage and communication, with a made-up
// /sys and /proc.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unistd.h>

#include <mrs/device/uav/UavDevices.h>

#include "bb/Agent.h"
#include "bb/Awareness.h"
#include "bb/Modules.h"

namespace {
	namespace fs = std::filesystem;
	using Lines = std::vector<std::string>;
	using State = bb::SensorLine::State;

	struct Fixture {
		fs::path root = fs::temp_directory_path() / ("bb-hardware-" + std::to_string(getpid()));
		std::unique_ptr<bb::Agent> agent;
		Lines lines;

		Fixture() {
			fs::remove_all(root);
			fs::create_directories(root);
			fs::copy(std::string(BB_SOURCE_DIR) + "/config", root / "config", fs::copy_options::recursive);
			setenv("BB_SCAN_ROOT", root.c_str(), 1);
			setenv("BB_PHOTOS", (root / "photos").c_str(), 1);
			setenv("BB_ASSETS", (root / "assets").c_str(), 1);
			File("proc/meminfo", "MemTotal: 2000000 kB\nMemFree: 1 kB\nMemAvailable: 500000 kB\n");
		}
		~Fixture() {
			agent.reset();
			fs::remove_all(root);
		}
		void File(const std::string &path, const std::string &text) {
			fs::create_directories((root / path).parent_path());
			std::ofstream(root / path, std::ios::binary) << text;
		}
		void Ethernet(const std::string &name, const std::string &device) {
			const std::string folder = "sys/class/net/" + name;
			fs::create_directories(root / folder);
			if (!device.empty()) {
				fs::create_directories(root / device);
				fs::create_directory_symlink(root / device, root / folder / "device");
			}
			File(folder + "/type", "1\n");
			File(folder + "/operstate", "up\n");
			File(folder + "/speed", "1000\n");
			Traffic(name, 1000, 500);
		}
		void Traffic(const std::string &name, int received, int sent) {
			File("sys/class/net/" + name + "/statistics/rx_bytes", std::to_string(received) + "\n");
			File("sys/class/net/" + name + "/statistics/tx_bytes", std::to_string(sent) + "\n");
		}
		// A USB device with one function. Returns the folder of that.
		std::string Usb(const std::string &address, const std::string &kind) {
			const std::string folder = "sys/bus/usb/devices/" + address + "/", inner = folder + address + ":1.0/";
			File(folder + "idVendor", "1234\n");
			File(folder + "idProduct", "5678\n");
			File(inner + "bInterfaceClass", kind + "\n");
			return inner;
		}
		void Start() {
			agent = std::make_unique<bb::Agent>((root / "config").string(), bb::MakeModules());
			agent->Tick();
		}
		bb::Result Run(const std::string &line) {
			lines.clear();
			std::optional<bb::Result> result;
			agent->Runner().Run(
			    line, bb::Source::CLI, [this](const std::string &text) { lines.push_back(text); },
			    [&result](const bb::Result &r) { result = r; });
			REQUIRE(result.has_value());
			return *result;
		}
		bb::Awareness Raw(const std::string &line) {
			REQUIRE(Run(line).ok);
			return bb::ReadAwareness(lines);
		}
		static std::string Detail(const bb::Awareness &a, const std::string &name) {
			for (const bb::Detail &detail : a.details)
				if (detail.name == name)
					return detail.value;
			return "";
		}
		template <class Line> static Line Named(const std::vector<Line> &all, const std::string &name) {
			for (const Line &line : all)
				if (line.name == name)
					return line;
			FAIL("no line " << name);
			throw 0;
		}
	};
} // namespace

TEST_CASE_FIXTURE(Fixture, "actuators with their actions, ranges and controllers") {
	File("proc/asound/card1/id", "USB\n");
	File("proc/asound/card1/pcm0p/sub0/status", "closed\n");
	File("proc/asound/card1/stream0", "Playback:\n  Status: Stop\n    Channels: 2\n    Rates: 44100, 48000\n"
	                                  "Capture:\n    Channels: 8\n    Rates: 96000\n");
	File(Usb("1-2", "01") + "sound/card1/number", "");
	Start();
	bb::Awareness a = Raw("actuators raw");
	CHECK(Run("actuators").message == "3 actuators, 1 fail");

	const auto speaker = Named(a.actuators, "speaker");
	CHECK(speaker.state == State::WORKS);
	CHECK(speaker.controller == "ALSA");
	REQUIRE(speaker.actions.size() == 1);
	CHECK(speaker.actions[0].name == "play FILE");
	CHECK(speaker.actions[0].range == "mp3, wav; 2 channels, 44100 to 48000 Hz");

	const auto display = Named(a.actuators, "display");
	CHECK(display.state == State::FAILS);
	CHECK(display.note == "nothing connected");
	CHECK(display.controller == "bb-display");
	REQUIRE(display.actions.size() == 2);
	CHECK(display.actions[1].range.find("idle") != std::string::npos);

	const auto commands = Named(a.actuators, "commands");
	CHECK(commands.controller == "robot controller");
	REQUIRE(commands.actions.size() == 1);
	CHECK(commands.actions[0].name == "A_RUN \"COMMAND\"");
	CHECK(commands.actions[0].range.find("show") != std::string::npos);
	CHECK(commands.actions[0].range.find("scan") == std::string::npos); // not for tasks

	File("proc/asound/card1/pcm0p/sub0/status", "state: RUNNING\nowner_pid   : 1\n");
	a = Raw("actuators raw speaker");
	CHECK(Detail(a, "state") == "busy, plays a sound");
	CHECK(Detail(a, "action") == "play FILE");
	File("config/commands.local.conf", "[player wav]\nrun =\n");
	a = Raw("actuators raw");
	CHECK(Named(a.actuators, "speaker").actions.at(0).range.find("commands.local.conf") != std::string::npos);
	CHECK(Named(a.actuators, "display").actions.size() == 2);
	CHECK_FALSE(Run("actuators arm").ok);
	CHECK_FALSE(Run("actuators a b").ok);
}

TEST_CASE_FIXTURE(Fixture, "the motors, battery and radio of an MRS robot") {
	Start();
	MRS::Device::Uav::RegisterUavDevices(agent->Head().Devices());
	agent->Head().Rebuild("@: MRS 0.1/\n"
	                      "D: D_H bb head.default 2 robot_type bb id 1 D_1..4/\n"
	                      "D_1: D_X body quadrotor.webots 0/\n"
	                      "D_2: D_M battery battery.webots 1 capacity_wh 50/\n"
	                      "D_3: D_C radio radio.webots 1 range_m 300/\n"
	                      "D_4: D_A gimbal gimbal.webots 0/\n");
	agent->Tick();
	const bb::Awareness a = Raw("actuators raw");
	CHECK(Named(a.actuators, "m_fl").controller == "fcu");
	CHECK(Named(a.actuators, "m_fl").actions.at(0).name == "A_MOT MOTOR_SPEED");
	CHECK(Named(a.actuators, "m_fl").actions.at(0).range.find("speed rad/s") == 0);
	const auto fcu = Named(a.actuators, "fcu");
	CHECK(fcu.controller == "robot controller");
	CHECK(fcu.actions.size() == 7);
	CHECK(fcu.actions.at(0).range == "altitude m, climb m/s; climb up to 2, speed_xy up to 8");
	CHECK(Detail(Raw("actuators raw fcu"), "controls") == "m_fl, m_fr, m_rl, m_rr");
	CHECK(Named(a.actuators, "gimbal").actions.at(0).range == "pitch rad, yaw rad; pitch -1.57 to 0.5");

	// Their ports are not there, so they fail.
	CHECK(Named(Raw("storage raw").storage, "battery").state == State::FAILS);
	CHECK(Detail(Raw("storage raw battery"), "in MRS") == "energy_wh 50");
	CHECK(Detail(Raw("communication raw radio"), "robots") == "broadcast (range_m 300)");
}

TEST_CASE_FIXTURE(Fixture, "storage with its size and what is left") {
	// Two sticks, of which Linux uses one.
	for (const std::string disk : {"sda", "sdb"}) {
		const std::string number = disk == "sda" ? "0" : "1";
		File(Usb("1-" + std::to_string(number[0] - '0' + 5), "08") + "host" + number + "/target" + number + ":0:0/" + number +
		         ":0:0:0/block/" + disk + "/size",
		     "");
		File("sys/class/block/" + disk + "/size", "4000000\n"); // of 512 bytes
	}
	fs::create_directories(root / "a stick");
	std::string folder = (root / "a stick").string();
	folder.replace(folder.find(' '), 1, "\\040");
	File("proc/mounts", "/dev/sdab1 / ext4 rw 0 0\n/dev/sda1 " + folder + " vfat rw 0 0\n");
	File("photos/one.jpg", std::string(1500, 'x'));
	File("photos/more/two.jpg", std::string(1500, 'x'));
	Start();
	bb::Awareness a = Raw("storage raw");
	CHECK(Run("storage").message == "4 storage devices");

	const auto memory = Named(a.storage, "memory");
	CHECK(memory.state == State::WORKS);
	CHECK(memory.holds == "memory");
	CHECK(memory.size == "2.0 GB");
	CHECK(memory.left == "512 MB");
	CHECK(memory.used == 0.75);
	CHECK_FALSE(memory.low);
	CHECK(agent->Head().Robot().self.Capacity("memory_kb") == 2000000);

	CHECK(Named(a.storage, "disk").used.has_value());
	const auto stick = Named(a.storage, "storage"), other = Named(a.storage, "storage_2");
	CHECK(stick.note == "mounted at " + (root / "a stick").string());
	CHECK(stick.used.has_value());
	CHECK(other.state == State::WAITS);
	CHECK(other.size == "2.0 GB");
	CHECK(other.left.empty());
	CHECK(other.note == "not mounted, so BB cannot use it");

	a = Raw("storage raw disk");
	CHECK(Detail(a, "photos") == "2 files, 3.0 KB");
	CHECK(Detail(a, "assets") == "no files");
	REQUIRE(a.fields.size() == 1);
	CHECK(a.fields[0].past.back().has_value());

	File("proc/meminfo", "MemTotal: 2000000 kB\nMemAvailable: 90000 kB\n");
	CHECK(Named(Raw("storage raw").storage, "memory").low);
	CHECK(Raw("storage raw memory").details.at(0).wrong);
	CHECK_FALSE(Run("storage attic").ok);
}

TEST_CASE_FIXTURE(Fixture, "communication devices with what goes over them") {
	Ethernet("eth0", "sys/devices/pci/net");
	Ethernet("docker0", ""); // no hardware
	Ethernet("rndis0", "sys/devices/700d0000.xudc/gadget");
	Ethernet("wlan0", "sys/devices/usb1/1-2/1-2:1.0"); // found on USB
	File(Usb("1-2", "ff") + "net/wlan0/type", "1\n");
	File("sys/class/net/wlan0/operstate", "down\n");
	File(Usb("1-3", "ff") + "ttyUSB0/x", "");
	Start();
	bb::Awareness a = Raw("communication raw");
	CHECK(Run("communication").message == "3 communication devices");
	const auto serial = Named(a.links, "serial");
	CHECK(serial.state == State::WAITS);
	CHECK(serial.link.empty());
	CHECK(serial.note == "found, but BB does not use it yet");
	const auto &wireless = a.links.at(0).port.find("USB") == 0 ? a.links[0] : a.links.at(1);
	CHECK(wireless.link == "down");

	std::this_thread::sleep_for(std::chrono::milliseconds(1100));
	Traffic("eth0", 101000, 500);
	agent->Tick();
	a = Raw("communication raw");
	const auto cable = std::find_if(a.links.begin(), a.links.end(), [](const auto &l) { return l.port == "J3 NET, eth0"; });
	REQUIRE(cable != a.links.end());
	CHECK(cable->state == State::WORKS);
	CHECK(cable->link == "1000 Mbit/s");
	CHECK(cable->received.find(" KB/s") != std::string::npos);
	CHECK(cable->sent == "0 B/s");
	REQUIRE(cable->traffic.past.size() == 60);
	CHECK(cable->traffic.past.back().value_or(0) > 50000);

	a = Raw("communication raw " + cable->name);
	CHECK(Detail(a, "received") == "101 KB since it was started");
	REQUIRE(a.fields.size() == 2);
	CHECK(a.fields[0].path == "receives");
	CHECK_FALSE(Run("communication drum").ok);
}
