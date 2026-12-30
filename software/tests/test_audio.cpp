// Sound as MRS views: the store, telling speech from noise, wav files, and hear with the virtual microphone.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unistd.h>

#include "Processors.h"
#include "Wav.h"
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace {
	namespace fs = std::filesystem;
	using Lines = std::vector<std::string>;
	constexpr int kRate = 16000;

	// A tone, or silence with some noise.
	void Append(std::vector<std::int16_t> &samples, double seconds, double loudness, int rate = kRate) {
		const std::size_t count = static_cast<std::size_t>(std::lround(seconds * rate));
		for (std::size_t i = 0; i < count; ++i)
			samples.push_back(static_cast<std::int16_t>(loudness * std::sin(0.3 * static_cast<double>(i))));
	}

	std::string Bytes(std::uint32_t number, int count) {
		std::string bytes;
		for (int i = 0; i < count; ++i)
			bytes += static_cast<char>(number >> (8 * i) & 0xFF);
		return bytes;
	}
	std::string Chunk(const std::string &name, const std::string &data) {
		return name + Bytes(static_cast<std::uint32_t>(data.size()), 4) + data + (data.size() % 2 ? std::string(1, '\0') : "");
	}
	std::string Wav(int kind, int channels, int rate, int bits, const std::string &data, const std::string &more = {}) {
		const int frame = channels * bits / 8;
		const std::string format = Bytes(kind, 2) + Bytes(channels, 2) + Bytes(rate, 4) + Bytes(rate * frame, 4) +
		                           Bytes(frame, 2) + Bytes(bits, 2) + more;
		const std::string body = "WAVE" + Chunk("fmt ", format) + Chunk("LIST", "abc") + Chunk("data", data);
		return "RIFF" + Bytes(static_cast<std::uint32_t>(body.size()), 4) + body;
	}
	std::string Wav16(const std::vector<std::int16_t> &samples, int rate = kRate) {
		std::string data;
		for (const std::int16_t sample : samples)
			data += Bytes(static_cast<std::uint16_t>(sample), 2);
		return Wav(1, 1, rate, 16, data);
	}

	struct Folder {
		std::string path = (fs::temp_directory_path() / ("bb-audio-" + std::to_string(getpid()))).string();
		Folder() {
			fs::remove_all(path);
			fs::copy(std::string(BB_SOURCE_DIR) + "/config", path, fs::copy_options::recursive);
			setenv("BB_SCAN_ROOT", (path + "/nothing").c_str(), 1);
		}
		~Folder() { fs::remove_all(path); }
		std::string File(const std::string &name, const std::string &text) const {
			std::ofstream(path + "/" + name, std::ios::binary) << text;
			return path + "/" + name;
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

	// The speech processor alone, fed with 50 ms at a time. Returns start and end of each stretch.
	std::vector<std::pair<double, double>> Speech(const std::vector<std::int16_t> &samples) {
		bb::SpeechProcessor processor({});
		MRS::Environment::Worldview world;
		std::vector<std::pair<double, double>> found;
		std::optional<double> last;
		const std::size_t step = 777; // no whole number of frames
		double t = 0;
		const auto look = [&] {
			processor.Tick(world, t);
			if (const auto end = world.Scalar("audio.speech_end", t); end && end != last) {
				found.emplace_back(*world.Scalar("audio.speech_start", t), *end);
				last = end;
				CHECK_FALSE(*world.Bool("audio.speech", t));
			}
		};
		for (std::size_t at = 0; at < samples.size(); at += step) {
			const auto from = samples.begin() + static_cast<std::ptrdiff_t>(at);
			const auto to = samples.begin() + static_cast<std::ptrdiff_t>(std::min(at + step, samples.size()));
			const bb::Sound sound{static_cast<double>(at) / kRate, kRate, {from, to}};
			t = sound.End();
			processor.Process(bb::ToView(sound), world, t);
			look();
		}
		t += 2;
		look();
		return found;
	}
} // namespace

TEST_CASE("a view carries sound and comes back") {
	const bb::Sound sound{1.5, 8000, {0, -32768, 32767}};
	const MRS::Environment::View view = bb::ToView(sound);
	CHECK(view.code == "V_AUD");
	const bb::Sound back = bb::SoundOf(view);
	CHECK(back.start == 1.5);
	CHECK(back.rate == 8000);
	CHECK(back.samples == sound.samples);
	CHECK_THROWS(bb::SoundOf({"V_AUD", 0, {}, "", ""}));
	CHECK_THROWS(bb::SoundOf({"V_BAT", 0, {1000, 1}, "", ""}));
}

TEST_CASE("the store keeps the last seconds") {
	bb::AudioStore store(2);
	CHECK(store.Between(0, 10).samples.empty());
	for (int i = 0; i < 30; ++i)
		store.Add({10 + i * 0.1, 1000, std::vector<std::int16_t>(100, static_cast<std::int16_t>(i))});
	CHECK(store.Start() == doctest::Approx(11));
	CHECK(store.End() == doctest::Approx(13));
	bb::Sound sound = store.Between(12, 12.2);
	CHECK(sound.start == doctest::Approx(12));
	REQUIRE(sound.samples.size() == 200);
	CHECK(sound.samples.front() == 20);
	CHECK(sound.samples.back() == 21);
	CHECK(store.Between(0, 100).samples.size() == 2000);
	CHECK(store.Between(12.5, 12).samples.empty());

	SUBCASE("a small difference of the clocks is no gap") {
		store.Add({13.02, 1000, {7}});
		CHECK(store.Between(12.999, 14).samples == std::vector<std::int16_t>{29, 7});
	}
	SUBCASE("a short gap becomes silence") {
		store.Add({13.1, 1000, {7}});
		CHECK(store.End() == doctest::Approx(13.101));
		CHECK(store.Between(13.05, 13.051).samples == std::vector<std::int16_t>{0});
	}
	SUBCASE("what it already has is not added again") {
		store.Add({12.9, 1000, std::vector<std::int16_t>(150, 7)});
		CHECK(store.End() == doctest::Approx(13.05));
	}
	SUBCASE("a long gap or another rate starts again") {
		store.Add({20, 1000, {7}});
		CHECK(store.Start() == 20);
		store.Add({20.001, 2000, {8}});
		CHECK(store.Between(0, 100).samples == std::vector<std::int16_t>{8});
	}
}

TEST_CASE("speech is told from the room") {
	std::vector<std::int16_t> samples;
	SUBCASE("two sentences, the first with a short pause") {
		Append(samples, 1, 20);
		Append(samples, 0.6, 5000);
		Append(samples, 0.4, 20);
		Append(samples, 0.6, 5000);
		Append(samples, 1.5, 20);
		Append(samples, 1, 3000);
		const auto found = Speech(samples); // the second ends with the sound
		REQUIRE(found.size() == 2);
		CHECK(found[0].first == doctest::Approx(1).epsilon(0.03));
		CHECK(found[0].second == doctest::Approx(2.6).epsilon(0.03));
		CHECK(found[1].first == doctest::Approx(4.1).epsilon(0.03));
		CHECK(found[1].second == doctest::Approx(5.1).epsilon(0.03));
	}
	SUBCASE("a click, and quiet sounds, are none") {
		Append(samples, 1, 0);
		Append(samples, 0.04, 20000);
		Append(samples, 1, 0);
		Append(samples, 1, 80);
		CHECK(Speech(samples).empty());
	}
	SUBCASE("a loud room is not speech, but speech in it is") {
		Append(samples, 6, 600);
		Append(samples, 1, 8000);
		Append(samples, 2, 600);
		const auto found = Speech(samples);
		REQUIRE(!found.empty());
		CHECK(found.back().first == doctest::Approx(6).epsilon(0.02));
		CHECK(found.back().second == doctest::Approx(7).epsilon(0.02));
	}
}

TEST_CASE("wav files are read as one channel of 16 bits") {
	const Folder folder;
	const auto read = [&](const std::string &wav) { return bb::WavReader(folder.File("a.wav", wav)).Read(100); };
	using Samples = std::vector<std::int16_t>;
	CHECK(read(Wav16({1, -2, 32767})) == Samples{1, -2, 32767});
	CHECK(read(Wav(1, 2, 48000, 16, Bytes(100, 2) + Bytes(300, 2))) == Samples{200});
	CHECK(read(Wav(1, 1, 48000, 24, Bytes(0xFFFE12, 3))) == Samples{-2});
	CHECK(read(Wav(1, 1, 48000, 32, Bytes(0x00050000, 4))) == Samples{5});
	CHECK(read(Wav(3, 1, 48000, 32, Bytes(0x3F000000, 4) + Bytes(0x7FC00000, 4))) == Samples{16384, 0}); // 0.5, not a number
	CHECK(read(Wav(0xFFFE, 1, 48000, 16, Bytes(9, 2),
	               Bytes(22, 2) + Bytes(16, 2) + Bytes(4, 4) + Bytes(1, 2) + std::string(14, 'x'))) == Samples{9});

	std::string endless = Wav16({1, 2, 3});
	endless.replace(endless.find("data") + 4, 4, std::string(4, '\xFF'));
	CHECK(read(endless) == Samples{1, 2, 3});
	bb::WavReader parts(folder.File("a.wav", Wav16({1, 2, 3}, 8000)));
	CHECK(parts.Rate() == 8000);
	CHECK(parts.Read(2) == Samples{1, 2});
	CHECK(parts.Read(2) == Samples{3});
	CHECK(parts.Read(2).empty());

	CHECK_THROWS_WITH(bb::WavReader(folder.path + "/none.wav"), "cannot read none.wav: no such file");
	CHECK_THROWS_WITH(read("ID3 and more, but no wav"), "cannot read a.wav: not a wav file");
	CHECK_THROWS_WITH(read(Wav16({})), "cannot read a.wav: no sound in it");
	CHECK_THROWS(read(Wav16({1}).substr(0, 30)));
	CHECK_THROWS(read(Wav(1, 1, 16000, 8, "ab")));
	CHECK_THROWS(read(Wav(1, 0, 16000, 16, "ab")));
	CHECK_THROWS(bb::WavReader(folder.path));
}

TEST_CASE_FIXTURE(Fixture, "hear plays a file to the virtual microphone") {
	std::vector<std::int16_t> samples;
	Append(samples, 0.3, 10);
	Append(samples, 0.5, 5000);
	File("speech.wav", Wav16(samples));
	Begin();
	const double before = Now();
	CHECK(Run("hear speech.wav").ok);
	CHECK(lines == Lines{"speech from 0.3 s to 0.8 s"});
	CHECK(Now() - before > 0.8); // at normal speed

	const bb::Sound heard = bb::RecentAudio(agent->Head()).Between(before, Now());
	CHECK(heard.samples == samples);
	const double from = *World().Scalar("audio.speech_start", Now()), to = *World().Scalar("audio.speech_end", Now());
	CHECK(bb::RecentAudio(agent->Head()).Between(from, to).samples.size() == doctest::Approx(0.5 * kRate).epsilon(0.05));

	SUBCASE("the sound stays when the tree is built again") {
		agent->Head().Rebuild(agent->Head().Definition());
		CHECK(bb::RecentAudio(agent->Head()).Between(before, Now()).samples == samples);
	}
	SUBCASE("a file without speech") {
		File("quiet.wav", Wav16(std::vector<std::int16_t>(1000, 3)));
		CHECK(Run("hear quiet.wav").message == "no speech in it");
		CHECK(lines.empty());
	}
}

TEST_CASE_FIXTURE(Fixture, "hear says what is wrong, and can be cancelled") {
	File("long.wav", Wav16(std::vector<std::int16_t>(kRate * 60, 3)));
	Begin();
	CHECK(Run("hear").message == "usage: hear FILE");
	CHECK(Run("hear none.wav").message == "cannot read none.wav: no such file");
	const std::uint64_t id = Start("hear long.wav");
	Until([i = 0]() mutable { return ++i > 5; });
	CHECK_FALSE(result.has_value());
	CHECK(Run("hear long.wav").message == "the virtual microphone is still hearing another file");
	agent->Runner().Cancel(id);
	Start("hear long.wav");
	CHECK_FALSE(result.has_value());
}

TEST_CASE_FIXTURE(Fixture, "a task can wait for speech") {
	std::vector<std::int16_t> samples;
	Append(samples, 0.5, 5000);
	File("speech.wav", Wav16(samples));
	File("tasks/wait.mrst",
	     "@: MRS 0.1/\nT: T_A ear.1 1 0 C_1 C_2 A_1/ C_1: C_? ?_1/ ?_1: audio.speech T/ C_2: C_N/ A_1: A_W 0.1/\n");
	Begin();
	REQUIRE(Run("task load tasks/wait.mrst").ok);
	REQUIRE(Run("task start").ok);
	Until([i = 0]() mutable { return ++i > 10; });
	CHECK(agent->State().task.succeeded == 0);
	CHECK(agent->State().task.path == Lines{"ear.1", "wait_speech"});
	const double before = Now();
	Start("hear speech.wav");
	CHECK(Until([this] { return agent->State().task.succeeded == 1; }));
	CHECK(Now() - before < 2);
}

// A USB microphone at card 1, and a program in place of arecord that brings `script`'s output.
struct UsbFixture : Fixture {
	std::string path_before = std::getenv("PATH");
	explicit UsbFixture(const std::string &script = "cat \"$BB_TEST_SOUND\"; sleep 20") {
		const std::string usb = "nothing/sys/bus/usb/devices/";
		const auto file = [this](const std::string &name, const std::string &text) {
			fs::create_directories(fs::path(path + "/" + name).parent_path());
			File(name, text);
		};
		file(usb + "1-2/idVendor", "0d8c\n");
		file(usb + "1-2/idProduct", "0014\n");
		file(usb + "1-2/bDeviceClass", "00\n");
		file(usb + "1-2/1-2:1.0/bInterfaceClass", "01\n");
		file(usb + "1-2/1-2:1.0/sound/card1/number", "\n");
		file("nothing/proc/asound/card1/pcm0c/info", "");
		file("bin/amixer", "#!/bin/sh\necho \"$@\" > " + path + "/volume\nexit 1\n");
		fs::permissions(path + "/bin/amixer", fs::perms::owner_all);
		file("bin/arecord", "#!/bin/sh\necho \"$@\" > " + path + "/args\n" + script + "\n");
		fs::permissions(path + "/bin/arecord", fs::perms::owner_all);
		setenv("PATH", (path + "/bin:" + path_before).c_str(), 1);
		setenv("BB_TEST_SOUND", (path + "/sound.raw").c_str(), 1);
	}
	~UsbFixture() { setenv("PATH", path_before.c_str(), 1); }
};

TEST_CASE_FIXTURE(UsbFixture, "a USB microphone fills the store") {
	std::vector<std::int16_t> samples;
	Append(samples, 0.1, 10, 48000);
	Append(samples, 0.3, 5000, 48000);
	samples.push_back(7);
	std::string raw;
	for (const std::int16_t sample : samples)
		raw += Bytes(static_cast<std::uint16_t>(sample), 2);
	File("sound.raw", raw.substr(0, raw.size() - 1)); // half a sample is still to come
	File("audio.local.conf", "[microphone]\nvolume = 80\n");
	Begin();
	const auto heard = [this] { return bb::RecentAudio(agent->Head()).Between(0, 1e9); };
	REQUIRE(Until([&] { return heard().samples.size() == samples.size() - 1; }));
	samples.pop_back();
	CHECK(heard().samples == samples);
	CHECK(heard().rate == 48000);
	CHECK(heard().End() <= Now());
	CHECK(Until([&] { return World().Scalar("audio.speech_end", Now()).has_value(); }));
	std::string args;
	std::getline(std::ifstream(path + "/args"), args);
	CHECK(args == "-q -D plughw:1,0 -t raw -f S16_LE -c 1 -r 48000 --buffer-time=500000 --period-time=50000");
	std::getline(std::ifstream(path + "/volume"), args);
	CHECK(args == "-q -c 1 sset Mic 80% cap");
}

TEST_CASE("microphone says what is wrong") {
	SUBCASE("it fails, and is tried again") {
		UsbFixture f("echo 'arecord: main:830: audio open error: Device or resource busy' >&2; exit 1");
		f.Begin();
		CHECK(f.Until([&] { return f.Run("microphone").ok && f.lines.at(0) != "microphone  hw:1,0  starts"; }));
		CHECK(f.lines.at(0) == "microphone  hw:1,0  does not work: arecord: main:830: audio open error: Device or resource busy");
		f.File("bin/arecord", "#!/bin/sh\nhead -c 9600 /dev/zero; sleep 20\n");
		CHECK(f.Until([&] { return f.Run("microphone").ok && f.lines.at(0) == "microphone  hw:1,0  -90 dB, no speech"; }));
	}
	SUBCASE("no sound comes") {
		UsbFixture f("sleep 20");
		f.Begin();
		CHECK(f.Until(
		    [&] { return f.Run("microphone").ok && f.lines.at(0) == "microphone  hw:1,0  does not work: it gives no sound"; }));
	}
	SUBCASE("it is turned off, or another one") {
		UsbFixture f;
		f.File("audio.conf", "[microphone]\nuse = none\n");
		f.Begin();
		CHECK(f.Run("microphone").message == "[microphone] in audio.conf turns it off");
		CHECK(f.lines == Lines{"microphone  hw:1,0  not used"});
		f.File("audio.conf", "[microphone]\nuse = ear\n");
		f.Begin();
		CHECK(f.Run("microphone").message == "audio.conf names the microphone 'ear', which is not in the tree");
		CHECK_FALSE(fs::exists(f.path + "/args"));
	}
	SUBCASE("there is none") {
		Fixture f;
		f.Begin();
		CHECK(f.Run("microphone").message == "no microphone is connected; 'scan' looks for a new one");
	}
}

TEST_CASE("a real microphone is deaf while BB hears a file") {
	UsbFixture f("while :; do head -c 9600 /dev/zero; sleep 0.1; done");
	std::vector<std::int16_t> samples;
	Append(samples, 0.5, 5000, 48000);
	f.File("speech.wav", Wav16(samples, 48000));
	f.Begin();
	REQUIRE(f.Until([&] { return bb::RecentAudio(f.agent->Head()).End() > 0; }));
	f.Start("hear speech.wav");
	const double before = f.Now();
	REQUIRE(f.Until([&] { return f.result.has_value(); }));
	const std::vector<std::int16_t> heard = bb::RecentAudio(f.agent->Head()).Between(before - 0.2, f.Now()).samples;
	CHECK(std::search(heard.begin(), heard.end(), samples.begin() + 2400, samples.end() - 2400) != heard.end());
	CHECK(f.lines.size() == 1);
}

TEST_CASE_FIXTURE(Fixture, "mistakes in audio.conf") {
	const auto problem = [this](const std::string &text) -> std::string {
		File("audio.conf", text);
		try {
			Begin();
		} catch (const std::exception &e) {
			return e.what();
		}
		return "";
	};
	CHECK(problem("[speech]\nsilence = 0,8\n") == "audio.conf line 2: expected a number from 0.1 to 10");
	CHECK(problem("[store]\nseconds = 1000\n") == "audio.conf line 2: expected a number from 5 to 300");
	CHECK(problem("[speech]\nloud = 3\n") == "audio.conf line 2: unknown setting 'loud'");
	CHECK(problem("[ear]\n") == "audio.conf line 1: unknown section [ear]");
	CHECK(problem("# nothing\n") == "");
	fs::remove(path + "/audio.conf");
	CHECK_NOTHROW(Begin());
}
