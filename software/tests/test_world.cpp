// What BB is aware of: how regular the views are, past fields, and the commands sensors, processors and world.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unistd.h>

#include "Records.h"
#include "bb/Agent.h"
#include "bb/Audio.h"
#include "bb/Awareness.h"
#include "bb/Camera.h"
#include "bb/Modules.h"

namespace {
	namespace fs = std::filesystem;
	using Lines = std::vector<std::string>;
	using MRS::Environment::View;

	const View kView{"V_TMP", 0, {21.5}, "", ""};

	struct Fixture {
		std::string path = (fs::temp_directory_path() / ("bb-world-" + std::to_string(getpid()))).string();
		std::unique_ptr<bb::Agent> agent;
		Lines lines;

		Fixture() {
			fs::remove_all(path);
			fs::copy(std::string(BB_SOURCE_DIR) + "/config", path, fs::copy_options::recursive);
			setenv("BB_SCAN_ROOT", (path + "/nothing").c_str(), 1);
			agent = std::make_unique<bb::Agent>(path, bb::MakeModules());
			agent->Tick();
		}
		~Fixture() {
			agent.reset();
			fs::remove_all(path);
		}
		std::optional<bb::Result> Start(const std::string &line) {
			lines.clear();
			std::optional<bb::Result> result;
			agent->Runner().Run(
			    line, bb::Source::CLI, [this](const std::string &text) { lines.push_back(text); },
			    [&result](const bb::Result &r) { result = r; });
			return result;
		}
		bb::Result Run(const std::string &line) {
			const auto result = Start(line);
			REQUIRE(result.has_value());
			return *result;
		}
		// The line that starts with these words, without the spaces between columns.
		std::string Line(const std::string &start) const {
			for (const std::string &line : lines) {
				std::string plain;
				for (const char c : line)
					if (c != ' ' || (!plain.empty() && plain.back() != ' '))
						plain += c;
				if (plain.compare(0, start.size() + 1, start + " ") == 0)
					return plain;
			}
			return "";
		}
		void Hear(double seconds, int loudness) {
			bb::Sound sound;
			sound.rate = 16000;
			sound.samples.resize(static_cast<std::size_t>(seconds * sound.rate));
			for (std::size_t i = 0; i < sound.samples.size(); ++i)
				sound.samples[i] = static_cast<std::int16_t>(loudness * std::sin(static_cast<double>(i) * 0.3));
			sound.start = agent->Head().Platform().Time() - seconds;
			agent->Head().Controller().InjectViews({bb::ToView(sound, "virtual_microphone")});
			agent->Tick();
		}
		bool Has(const std::string &text, const std::string &part) const { return text.find(part) != std::string::npos; }
	};
} // namespace

TEST_CASE("a sensor that gave views regularly is late when they stop") {
	bb::ViewRecord record;
	for (int i = 0; i < 5; ++i)
		record.Add(kView, i * 0.2, {});
	CHECK_FALSE(record.Rate()); // too early to tell
	CHECK_FALSE(record.Late(100));
	for (int i = 5; i < 60; ++i)
		record.Add(kView, i * 0.2 + (i == 50 ? 0.1 : 0), {}); // one comes a bit later
	REQUIRE(record.Rate());
	CHECK(*record.Rate() == doctest::Approx(5));
	CHECK_FALSE(record.Late(record.Last() + 2.9));
	CHECK(record.Late(record.Last() + 3.1));
	CHECK(record.Values() == std::vector<double>{21.5});

	SUBCASE("a slow one has more time") {
		bb::ViewRecord slow;
		for (int i = 0; i < 20; ++i)
			slow.Add(kView, i * 10, {});
		CHECK_FALSE(slow.Late(slow.Last() + 45));
		CHECK(slow.Late(slow.Last() + 51));
	}
	SUBCASE("a sensor for events is never late") {
		bb::ViewRecord events;
		for (int i = 0; i < 20; ++i)
			events.Add(kView, i / 2 * 60 + i % 2 * 0.1, {});
		CHECK_FALSE(events.Rate());
		CHECK_FALSE(events.Late(1e6));
	}
}

TEST_CASE("a sensor whose views do not change is stuck") {
	bb::ViewRecord record;
	for (int i = 0; i <= 30; ++i)
		record.Add(kView, i * 0.2, 7);
	CHECK(record.StuckSince(6.1) == 0.0);
	record.Add(kView, 6.2, 8);
	CHECK_FALSE(record.StuckSince(6.3));
	for (int i = 0; i <= 30; ++i)
		record.Add(kView, 7 + i * 0.2, {}); // may be the same
	CHECK_FALSE(record.StuckSince(13));
	record.Add(kView, 20, 9);
	record.Add(kView, 30, 9); // after a pause
	CHECK_FALSE(record.StuckSince(30));
}

TEST_CASE("changes of a field are kept") {
	MRS::Environment::Worldview world;
	bb::FieldRecord record;
	world.SetMaxAge("door", 2);
	const std::vector<bool> open{false, true, true, false, true};
	for (std::size_t i = 0; i < open.size(); ++i) {
		world.SetBool("door", open[i], static_cast<double>(i));
		world.SetScalar("light", 1, static_cast<double>(i));
		record.Update(world, static_cast<double>(i));
	}
	CHECK(record.Changes("light") == nullptr); // MRS keeps those
	REQUIRE(record.Changes("door"));
	CHECK(record.Changes("door")->size() == 4);
	CHECK(record.TrueBetween("door", 0, 5) == std::pair<int, double>(2, 3));
	CHECK(record.TrueBetween("door", 2, 4.5) == std::pair<int, double>(2, 1.5));
	record.Update(world, 7); // too old by now
	CHECK_FALSE(record.Changes("door")->back().value.has_value());
	CHECK(record.TrueBetween("door", 0, 9) == std::pair<int, double>(2, 5));
	world.Erase("door");
	record.Update(world, 8);
	CHECK(record.Changes("door")->size() == 5);
	CHECK(record.TrueBetween("window", 0, 9) == std::pair<int, double>(0, 0));
}

TEST_CASE("sensors that wait say what for") {
	Fixture f;
	const bb::Result result = f.Run("sensors");
	CHECK(result.ok);
	CHECK(result.message == "2 sensors, 0 work, 0 fail");
	CHECK(f.Line("virtual_microphone") == "virtual_microphone waits V_AUD - never hears the files of 'hear'");
	CHECK(f.Line("virtual_camera") == "virtual_camera waits V_IMG - never sees the files of 'see'");
	CHECK_FALSE(f.Run("sensors nose").ok);
	CHECK_FALSE(f.Run("sensors a b").ok);
}

TEST_CASE("a sensor with its views, processors and fields") {
	Fixture f;
	f.Hear(0.1, 3000);
	CHECK(f.Run("sensors virtual_microphone").ok);
	CHECK(f.Has(f.Line("view"), "V_AUD, 0.0 s ago"));
	CHECK(f.Line("read by") == "read by AudioStore, Speech, Cue");
	CHECK(f.Has(f.Line("field"), "audio.level"));
	CHECK(f.Run("sensors virtual_camera").ok);
	CHECK(f.Line("view") == "view V_IMG, never");
	CHECK(f.Run("processors").ok);
	CHECK(f.Has(f.Line("V_AUD -> Speech"), " ms"));
}

TEST_CASE("processors, also those that wait for a sensor") {
	Fixture f;
	CHECK(f.Run("processors").message == "8 work, 23 wait");
	CHECK(f.Line("V_IMG -> Scene") == "V_IMG -> Scene no view yet -> camera");
	CHECK(f.Line("V_IMG -> PictureStore") == "V_IMG -> PictureStore no view yet");
	CHECK(f.Line("V_BAT -> BatteryProcessor") == "V_BAT -> BatteryProcessor waits -> battery, battery.low, battery.critical");
	CHECK(f.Line("geo.position -> GeoToLocalProcessor") == "geo.position -> GeoToLocalProcessor waits -> pose.enu");
	CHECK_FALSE(f.Run("processors all").ok);
	CHECK(f.Run("processors BatteryProcessor").ok);
	CHECK(f.Line("state") == "state waits for a sensor for V_BAT");
	CHECK(f.Run("processors Scene").ok);
	CHECK(f.Line("state") == "state works, no view yet");
}

TEST_CASE("world fields") {
	Fixture f;
	CHECK(f.Run("world").ok);
	CHECK(f.Line("audio.cue") == "audio.cue not known yet Cue");
	CHECK(f.Line("camera.motion") == "camera.motion no 0.0 s ago Scene");
	CHECK(f.Run("world audio").ok);
	CHECK(f.Line("camera.motion").empty());
	CHECK_FALSE(f.Line("audio.speech").empty());

	CHECK(f.Run("world pose.enu.x").message == "pose.enu.x is not known: GeoToLocalProcessor waits for the field geo.position");
	const bb::Result battery = f.Run("world battery.low");
	CHECK_FALSE(battery.ok);
	CHECK(battery.message == "battery.low is not known: BatteryProcessor waits for a sensor for V_BAT");
	CHECK(f.Run("world cam").message == "no field 'cam'; 'world' lists them");
	CHECK_FALSE(f.Run("world a b").ok);
}

TEST_CASE("one field, with a condition that MRS and warn take") {
	Fixture f;
	f.Hear(0.1, 3000);
	CHECK(f.Run("world audio.level").ok);
	CHECK(f.Has(f.Line("value"), " dB, 0."));
	CHECK(f.Line("old") == "old after 1 s");
	CHECK(f.Line("from") == "from Speech, reads V_AUD");
	const std::string number = f.Line("in a task").substr(10), warn = f.Line("in warn").substr(8);
	CHECK(f.Run("warn \"" + warn + "\"").ok);
	CHECK(f.Run("world audio.level").ok);
	CHECK(f.Line("warns") == "warns " + warn);
	CHECK(f.Run("world raw audio.level").ok);
	const bb::Awareness level = bb::ReadAwareness(f.lines);
	REQUIRE(level.fields.size() == 1);
	CHECK(level.fields[0].past.size() == 600);
	CHECK(level.fields[0].past.back().has_value());
	REQUIRE(level.limits.size() == 1);
	CHECK(level.limits[0].text == warn);
	CHECK(f.Run("warn motion").ok);
	CHECK(f.Run("world camera.motion").ok);
	CHECK(f.Line("warns") == "warns motion: yes");
	CHECK(f.Run("warn stop").ok);
	CHECK(f.Run("world camera.motion").ok);
	CHECK(f.Line("warns").empty());
	CHECK(f.Run("world audio.speech").ok);
	CHECK(f.Has(f.Line("last minute"), "yes 1 time")); // the sound was loud enough
	CHECK(f.Run("world camera.motion").ok);
	CHECK(f.Line("last minute") == "last minute never yes");
	CHECK(f.Run("world audio.speech").ok);
	CHECK(f.Line("in a task") == "in a task C_? ?_1/ with ?_1: audio.speech T/");
	CHECK(f.Run("task add \"T: T_A w.1 1 0 C_1 C_2 A_1/ C_1: " + number + "/ C_2: C_N/ A_1: A_W 0/\"").ok);
	CHECK(f.Run("task add \"T: T_A w.2 1 0 C_1 C_2 A_1/ C_1: C_? ?_1/ ?_1: audio.speech T/ C_2: C_N/ A_1: A_W 0/\"").ok);

	f.agent->Head().Controller().World().SetId("audio.cue", "command", f.agent->Head().Platform().Time());
	f.agent->Tick();
	CHECK(f.Run("world audio.cue").ok);
	CHECK(f.Has(f.Line("before"), "before command 0.0 s ago"));
	CHECK(f.Run("world raw audio.cue").ok);
	const bb::Awareness cue = bb::ReadAwareness(f.lines);
	CHECK(cue.fields.empty());
	CHECK(cue.details.back().name == "before");
}

TEST_CASE("the same for the display") {
	Fixture f;
	f.Hear(0.1, 3000);
	f.Hear(0.1, 0);
	const int count = f.agent->State().activity.count;
	const bb::Result sum = f.Run("sensors raw");
	CHECK(sum.message == f.Run("sensors").message);
	CHECK(f.agent->State().activity.count == count + 1); // only the one that a person gives
	CHECK(f.Run("sensors raw").ok);
	const bb::Awareness sensors = bb::ReadAwareness(f.lines);
	REQUIRE(sensors.sensors.size() == 2);
	CHECK(sensors.sensors[0].name == "virtual_microphone");
	CHECK(sensors.sensors[0].views == "V_AUD");
	CHECK(sensors.sensors[0].age.has_value());
	CHECK_FALSE(sensors.sensors[1].age.has_value());

	CHECK(f.Run("processors raw").ok);
	const bb::Awareness processors = bb::ReadAwareness(f.lines);
	CHECK(processors.processors.size() == 31);
	CHECK(processors.processors[0].active);
	CHECK_FALSE(processors.processors.back().active);

	CHECK(f.Run("world raw audio").ok);
	const bb::Awareness world = bb::ReadAwareness(f.lines);
	REQUIRE(world.fields.size() >= 3);
	using Kind = bb::FieldLine::Kind;
	CHECK(world.fields[0].path == "audio.cue");
	CHECK(world.fields[0].kind == Kind::UNKNOWN);
	CHECK(world.fields[0].past.empty());
	CHECK(world.fields[1].path == "audio.level");
	CHECK(world.fields[1].kind == Kind::NUMBER);
	REQUIRE(world.fields[1].past.size() == 120);
	CHECK(world.fields[1].past.back().has_value());
	CHECK_FALSE(world.fields[1].past.front().has_value());
	CHECK(world.fields[2].path == "audio.speech");
	CHECK(world.fields[2].kind == Kind::FLAG);
	REQUIRE(world.fields[2].past.size() == 120);
	CHECK(world.fields[2].past.back() == 1.0);

	CHECK(f.Run("world raw audio.cue").ok);
	const bb::Awareness cue = bb::ReadAwareness(f.lines);
	REQUIRE(cue.details.size() == 2);
	CHECK(cue.details[0].value == "not known yet");
	CHECK_FALSE(f.Run("world raw nose").ok);
}

TEST_CASE("the newest view of one sensor for the display") {
	Fixture f;
	f.Hear(0.5, 3000);
	CHECK(f.Run("sensors raw virtual_microphone").ok);
	const bb::Awareness ear = bb::ReadAwareness(f.lines);
	CHECK(ear.wave.seconds == 10);
	REQUIRE(ear.wave.levels.size() == 400);
	CHECK_FALSE(ear.wave.levels[300].has_value());
	REQUIRE(ear.wave.levels[390].has_value());
	CHECK(*ear.wave.levels[390] == doctest::Approx(20 * std::log10(3000 / 32768.0)).epsilon(0.02));
	CHECK(ear.wave.speech.size() == 400);
	CHECK(f.Line("sound").empty()); // those lines are for people
	CHECK(f.Run("sensors virtual_microphone").ok);
	CHECK(f.Line("sound") == "sound 16000 samples/s");

	bb::Picture picture;
	picture.camera = "virtual_camera";
	picture.width = 4;
	picture.height = 2;
	picture.data = std::string("\xFF\xD8 not really \0 one", 20);
	f.agent->Head().Controller().InjectViews({bb::ToView(picture)});
	f.agent->Tick();
	CHECK(f.Run("sensors raw virtual_camera").ok);
	const bb::Awareness eye = bb::ReadAwareness(f.lines);
	CHECK(eye.picture == picture.data);
	CHECK(std::any_of(eye.details.begin(), eye.details.end(),
	                  [](const bb::Detail &d) { return d.name == "picture" && d.value == "4x2, 1 KB"; }));

	// Neither leaves BB over the network.
	for (const std::string name : {"virtual_camera", "virtual_microphone"}) {
		bb::Request request{"sensors raw " + name, bb::Source::NETWORK};
		request.network = request.read_only = true;
		f.lines.clear();
		std::optional<bb::Result> result;
		f.agent->Runner().Run(
		    request, [&f](const std::string &text) { f.lines.push_back(text); }, [&result](const bb::Result &r) { result = r; });
		REQUIRE(result);
		CHECK(result->ok);
		const bb::Awareness far = bb::ReadAwareness(f.lines);
		CHECK_FALSE(far.details.empty());
		CHECK(far.picture.empty());
		CHECK(far.wave.levels.empty());
	}
}

TEST_CASE("the numbers of a view have names and a past") {
	bb::ViewRecord record;
	for (int i = 0; i < 100; ++i)
		record.Add(kView, i, {});
	CHECK(record.Past().size() == 61);
	CHECK(record.Past().front().t == 39);
	CHECK(bb::ValueNames("V_BAT").at(1) == "remaining");
	CHECK(bb::ValueNames("V_TMP").empty());
}

TEST_CASE("programs draw sound, pictures and values") {
	Fixture f;
	const auto write = [&f](const std::string &name, const std::string &text) { std::ofstream(f.path + "/" + name) << text; };
	// Each keeps what it got, and the second one makes a picture too.
	write("world.local.conf", "[visualizer ear]\nfor = sound\nrun = cp {data} " + f.path + "/got.wav\n" +
	                              "[visualizer both]\nfor = picture, values\nrun = sh both.sh {data} {result}\n");
	write("both.sh", "cp $1 got; echo no > $2; echo seen");
	write("camera.local.conf", "[tool eye]\nrun = cp {photo} " + f.path + "/got.jpg\n");
	const auto read = [&f](const std::string &name) {
		std::ifstream file(f.path + "/" + name, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), {});
	};
	const auto run = [&f](const std::string &line) {
		f.lines.clear();
		std::optional<bb::Result> result;
		f.agent->Runner().Run(
		    line, bb::Source::CLI, [&f](const std::string &text) { f.lines.push_back(text); },
		    [&result](const bb::Result &r) { result = r; });
		for (int i = 0; i < 500 && !result; ++i) {
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			f.agent->Tick();
		}
		REQUIRE(result);
		return *result;
	};

	CHECK(run("sensors virtual_microphone --with ear").message == "virtual_microphone has given nothing to draw yet");
	f.Hear(0.5, 3000);
	REQUIRE(run("sensors virtual_microphone --with ear").ok);
	const std::string wav = read("got.wav");
	CHECK(wav.substr(0, 4) == "RIFF");
	CHECK(static_cast<double>(wav.size() - 44) == doctest::Approx(16000).epsilon(0.1)); // half a second, 2 bytes each
	CHECK(f.agent->State().looks == 0);                                                 // it made no picture
	CHECK(f.Run("sensors virtual_microphone").ok);
	CHECK(f.Line("draw") == "draw --with ear, spectrum");

	// A number, a yes or no, and a word.
	REQUIRE(run("world audio.level --with both").message.find("both made no usable picture") == 0);
	CHECK(read("got").find("time,audio.level\n-") == 0);
	REQUIRE_FALSE(run("world audio.speech --with both").ok);
	CHECK(read("got").find("time,audio.speech\n") == 0);
	CHECK(read("got").find(",1\n") != std::string::npos);

	bb::Picture picture;
	picture.camera = "virtual_camera";
	picture.width = picture.height = 1;
	picture.data = "\xFF\xD8 not really one";
	f.agent->Head().Controller().InjectViews({bb::ToView(picture)});
	f.agent->Tick();
	REQUIRE(run("sensors virtual_camera --with eye").ok); // a tool of `investigate`
	CHECK(read("got.jpg") == picture.data);

	CHECK(run("sensors virtual_camera --with ear").message == "ear draws sound, not picture; for that: both, edges, eye, faces");
	CHECK(run("world audio.level --with spectrum").message == "spectrum draws sound, not values; for that: both");
	CHECK(run("sensors virtual_camera --with none").message == "no program 'none' in world.conf or camera.conf");
	CHECK(run("sensors none --with ear").message == "no sensor 'none'; 'sensors' lists them");
	CHECK(run("world a.b --with both").message == "no value of a field 'a.b'; 'world' lists them");
	CHECK(run("sensors virtual_camera --with").message == "usage: sensors NAME --with PROGRAM");
	CHECK_FALSE(run("processors Scene --with ear").ok);

	// A key that may only read starts no program.
	bb::Request request{"sensors virtual_camera --with eye", bb::Source::NETWORK};
	request.network = request.read_only = true;
	std::optional<bb::Result> result;
	f.agent->Runner().Run(request, {}, [&result](const bb::Result &r) { result = r; });
	REQUIRE(result);
	CHECK(result->message == "this key may only watch, and --with starts a program");

	write("world.local.conf", "[visualizer ear]\nfor = smell\n");
	CHECK(run("sensors virtual_camera --with eye").message.find("for is one or more of sound, picture and values") !=
	      std::string::npos);
	CHECK(run("sensors virtual_camera").ok); // which says what is wrong
	CHECK(f.Line("draw").find("world.local.conf line 2") != std::string::npos);
	write("world.local.conf", "[visualizer ear]\nfor = sound\n");
	CHECK(run("sensors virtual_camera --with eye").message == "world.conf: [visualizer ear] needs 'run' and 'for'");
}
