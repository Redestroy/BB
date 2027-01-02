// The display program, without an agent and a screen: drawing, resizing, the face, its rules, the keyboard and the layout.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <fstream>
#include <sstream>
#include <unistd.h>

#include <turbojpeg.h>

#include "Face.h"
#include "Input.h"
#include "Keyboard.h"
#include "Mood.h"
#include "Settings.h"
#include "Ui.h"
#include "bb/display/PixelDisplay.h"

using namespace bb::display;
using Names = std::vector<std::string>;

namespace {
	constexpr Color kRed = 0xFFFF0000, kBlue = 0xFF0000FF;

	std::string Config(const std::string &name) {
		std::ifstream in(std::string(BB_SOURCE_DIR) + "/config/" + name);
		std::ostringstream text;
		text << in.rdbuf();
		return text.str();
	}

	// A screen that keeps what it was sent.
	struct Sent {
		Image picture;
		int writes = 0, first = 0, rows = 0;
		bool ready = true;
	};
	struct TestScreen : ScreenPort {
		TestScreen(Size s, Sent &o) : size(s), out(o) {}
		Size GetSize() const override { return size; }
		void Write(const Image &picture, int first, int rows) override {
			out.picture = picture;
			++out.writes;
			out.first = first;
			out.rows = rows;
		}
		bool Ready() override { return out.ready; }
		Size size;
		Sent &out;
	};

	Key Text(const std::string &text) {
		return {Key::Kind::TEXT, text};
	}

	int Lit(const Image &image, int top, int bottom) {
		int lit = 0;
		for (int y = top; y < bottom; ++y)
			for (int x = 0; x < image.Width(); ++x)
				lit += image.Pixel(x, y) != kBlack && image.Pixel(x, y) != kClear;
		return lit;
	}
} // namespace

TEST_CASE("drawing stays inside the picture") {
	Image image(4, 3);
	image.FillRect({-5, -5, 7, 7}, kRed);
	CHECK(image.Pixel(1, 1) == kRed);
	CHECK(image.Pixel(2, 1) == kClear);
	image.SetPixel(9, 9, kRed);
	CHECK(image.Pixel(9, 9) == kClear);
	image.DrawLine({0, 2}, {30, 2}, kBlue);
	CHECK(image.Pixel(3, 2) == kBlue);
	image.DrawRect({-1, -1, 100, 100}, kBlue);
	image.DrawText({2, 1}, "W\xC4\x81\xFF", Font::Small(), kRed);
}

TEST_CASE("a region is copied, enlarged and mirrored, without its clear pixels") {
	Image from(3, 1);
	from.SetPixel(1, 0, kRed);
	from.SetPixel(2, 0, kBlue);
	Image to(4, 2, kWhite);
	to.Draw({0, 0}, from, {1, 0, 2, 1}, 2);
	CHECK(to.Pixel(1, 1) == kRed);
	CHECK(to.Pixel(2, 0) == kBlue);
	to = Image(3, 1, kWhite);
	to.Draw({0, 0}, from, 1, true);
	CHECK(to.Pixel(0, 0) == kBlue);
	CHECK(to.Pixel(1, 0) == kRed);
	CHECK(to.Pixel(2, 0) == kWhite);
}

TEST_CASE("shapes have the size they should, without in-between colours") {
	const auto count = [](const Image &image) {
		int red = 0;
		for (int y = 0; y < image.Height(); ++y)
			for (int x = 0; x < image.Width(); ++x) {
				CHECK((image.Pixel(x, y) == kRed || image.Pixel(x, y) == kClear));
				red += image.Pixel(x, y) == kRed;
			}
		return red;
	};
	Image image(60, 40);
	image.FillEllipse({30, 20}, 20, 10, kRed);
	CHECK(count(image) == doctest::Approx(628).epsilon(0.02)); // pi * 20 * 10
	CHECK(image.Pixel(10, 20) == kRed);
	CHECK(image.Pixel(9, 20) == kClear);
	image = Image(60, 40);
	image.FillPolygon({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, kRed);
	CHECK(count(image) == 100);
	image.Fill(kClear);
	image.DrawStroke({{10, 10}, {30, 10}}, 4, kRed);
	CHECK(count(image) == doctest::Approx(92.6).epsilon(0.06));
	image.FillEllipse({-100, 900}, 50, 50, kRed); // outside
	image.FillPolygon({{-50, -50}, {200, -50}, {200, 200}, {-50, 200}}, kRed);
	CHECK(count(image) == 60 * 40);
}

TEST_CASE("text is UTF-8, also in Latvian") {
	const std::string text = "burk\xC4\x81 \xE2\x82\xAC \xF0\x9F\x99\x82";
	CHECK(Characters(text).size() == 9);
	CHECK(Utf8(Characters(text)) == text);
	CHECK(Characters("\xC4") == std::vector<char32_t>{'?'});
	CHECK(Font::Large().Rows(0x101) != Font::Large().Rows('?'));
	CHECK(Font::Small().Rows(0x1F642) == Font::Small().Rows('?'));
	Image image(40, 32);
	CHECK(image.DrawText({2, 2}, "ab", Font::Large(), kRed) == 30);
	const int plain = Lit(image, 0, 32);
	CHECK(plain > 50);
	image.DrawText({2, 2}, "ab", Font::Large(), kRed, kBlue, 1);
	CHECK(Lit(image, 0, 32) > plain); // the outline goes around the letters, not over them
	int red = 0;
	for (int y = 0; y < 32; ++y)
		for (int x = 0; x < 40; ++x)
			red += image.Pixel(x, y) == kRed;
	CHECK(red == plain);
}

TEST_CASE("long lines break between words") {
	CHECK(Wrap("one two three", 7) == Names{"one two", "three"});
	CHECK(Wrap("abcdefgh", 3) == Names{"abc", "def", "gh"});
	CHECK(Wrap("a\n\nb", 9) == Names{"a", "", "b"});
	CHECK(Wrap("", 9) == Names{""});
	CHECK(Shorten("abcdef", 5) == "ab...");
	CHECK(Shorten("abcde", 5) == "abcde");
}

TEST_CASE("layers become one frame that is enlarged in whole steps") {
	Sent sent;
	PixelDisplay display(std::make_unique<TestScreen>(Size{7, 5}, sent), {{3, 2}, 0, false, kBlack});
	display.Layer(1).SetPixel(0, 0, kRed);
	display.Layer(0).Fill(kBlue);
	display.Show();
	CHECK(sent.rows == 5);
	CHECK(sent.picture.Pixel(0, 0) == kRed);
	CHECK(sent.picture.Pixel(1, 1) == kRed);
	CHECK(sent.picture.Pixel(2, 0) == kBlue);
	CHECK(sent.picture.Pixel(6, 0) == kBlack);
	CHECK(sent.picture.Pixel(0, 4) == kBlack);

	display.Show();
	CHECK(sent.writes == 1); // nothing has changed
	display.Layer(1).SetPixel(0, 1, kRed);
	display.Show();
	CHECK(sent.writes == 2);
	CHECK(sent.first == 2);
	CHECK(sent.rows == 2);

	sent.ready = false;
	display.Show();
	CHECK(sent.writes == 2);
	sent.ready = true;
	display.Show(); // something else was on the screen
	CHECK(sent.rows == 5);
}

TEST_CASE("the frame can be turned, stretched and made smaller") {
	const auto show = [](Size screen, const DisplayOptions &options) {
		Sent sent;
		PixelDisplay display(std::make_unique<TestScreen>(screen, sent), options);
		display.Layer(0).Fill(kBlue);
		display.Layer(0).SetPixel(0, 0, kRed);
		display.Show();
		return sent.picture;
	};
	CHECK(show({2, 3}, {{3, 2}, 90}).Pixel(1, 0) == kRed);
	CHECK(show({3, 2}, {{3, 2}, 180}).Pixel(2, 1) == kRed);
	CHECK(show({2, 3}, {{3, 2}, 270}).Pixel(0, 2) == kRed);
	CHECK(show({7, 5}, {{3, 2}, 0, true}).Pixel(6, 0) == kBlue);
	CHECK(show({300, 200}, {{600, 400}}).Pixel(299, 199) == kBlue);
	Sent sent;
	CHECK_THROWS_AS(PixelDisplay(std::make_unique<TestScreen>(Size{3, 3}, sent), {{3, 3}, 45}), std::invalid_argument);
}

TEST_CASE("a picture file is a screen too") {
	const std::string path = "/tmp/bb-display-" + std::to_string(getpid()) + ".ppm";
	OpenScreen("file " + path + " 2x1")->Write(Image(2, 1, kRed), 0, 1);
	std::ifstream in(path, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	CHECK(text.str() == std::string("P6\n2 1\n255\n\xFF\0\0\xFF\0\0", 17));
	unlink(path.c_str());
	for (const std::string bad : {"", "file", "file x", "file x 2x", "file x 0x5", "laser /dev/x", "framebuffer /no/such"})
		CHECK_THROWS_AS(OpenScreen(bad), std::runtime_error);
}

TEST_CASE("the settings and the face in config fit together") {
	Settings settings;
	settings.Read(Config("display.conf"), "display.conf");
	Face face(Config("face.txt"), settings.color, settings.display.background);
	for (const auto &entry : settings.faces)
		CHECK(face.Has(entry.second));
	for (const char *state : {"idle", "asleep", "cold", "hot", "tired", "stress1", "stress2", "stress3"})
		CHECK(face.Has(state));
	CHECK(*FindCommand(settings.views, "task list") == View::TASK);
	CHECK(FindCommand(settings.views, "task start") == nullptr);
	CHECK(FindCommand(settings.faces, "player") == nullptr);

	settings.Read("turn = 90\n", "x");
	CHECK(settings.display.turn == 90);
	for (const char *bad :
	     {"turn = 45", "turn", "color = red", "size = 1", "text = 7", "frame = 3", "view x = y", "memory = 1 2", "hot ="})
		CHECK_THROWS_AS(settings.Read(bad, "x"), std::runtime_error);
}

TEST_CASE("faces are made of parts with animations") {
	const std::string text = "# it's a comment\nsize 8 4\npart a 0 0 4\npart b 4 0 4\n\nframe on\nbox face 0 0 2 4\n\n"
	                         "frame off\nbox back 0 0 2 4\nbox #112233 2 0 2 4\n\n"
	                         "animation wink\non 1000\noff 500\n\nanimation once\non 1000\noff 0\n\n"
	                         "expression idle\na wink\nb on mirrored\n\nexpression x\na once\n\nexpression y\nb none\n";
	Face face(text, kWhite, kBlack);
	CHECK(face.Expressions() == Names{"idle", "x", "y"});
	// Twice the size, in the middle of an area that is too wide.
	const auto pixel = [&](double now, int x) {
		Image image(20, 8);
		face.Draw(image, {0, 0, 20, 8}, now);
		CHECK(image.Pixel(1, 0) == kClear);
		return image.Pixel(2 + 2 * x, 7);
	};
	face.Wear({"idle"}, 10);
	CHECK(pixel(10.5, 1) == kWhite);
	CHECK(pixel(10.5, 2) == kClear);
	CHECK(pixel(10.5, 5) == kClear);
	CHECK(pixel(10.5, 6) == kWhite); // mirrored
	CHECK(pixel(11.2, 1) == kBlack);
	CHECK(pixel(11.2, 2) == 0xFF112233);
	CHECK(pixel(11.7, 1) == kWhite);
	face.Wear({"idle", "x", "y", "unknown"}, 20);
	CHECK(pixel(99, 1) == kBlack);
	CHECK(pixel(99, 6) == kClear);

	for (const std::string bad :
	     {"", "size 4 1", "size 4 1\nframe f", "frame f\nx\n", "animation a\nf 10\n", "jump",
	      "size 4 1\nexpression idle\nnose f\n", "frame f\nbox red 0 0 1 1\n", "frame f\nline face 3 1 1 2\n",
	      "frame f\nellipse face 1 1 nan 1\n", "frame f\nround face 2 1 1 2 2\n"})
		CHECK_THROWS_AS(Face(bad, kWhite, kBlack), std::runtime_error);
}

TEST_CASE("the face follows the commands and the machine") {
	Settings settings;
	settings.Read(Config("display.conf"), "display.conf");
	Mood mood(settings);
	bb::Status status;
	status.activity = {4, "tree"};
	CHECK_FALSE(mood.Update(status, 0)); // before the display was started
	CHECK(mood.Expressions(0) == Names{"idle"});

	// A short command keeps its face for three seconds.
	status.activity = {5, "scan"};
	CHECK(mood.Update(status, 10));
	CHECK_FALSE(mood.Update(status, 11));
	CHECK(mood.Expressions(12.9) == Names{"idle", "scan"});
	CHECK(mood.Expressions(13.1) == Names{"idle"});

	// A long one until it ends, with others in between.
	status.activity = {6, "play a.wav"};
	status.running = {"play a.wav"};
	mood.Update(status, 20);
	CHECK(mood.Expressions(60) == Names{"idle", "whistle"});
	status.activity = {7, "help"};
	mood.Update(status, 61);
	CHECK(mood.Expressions(62) == Names{"idle", "blink"});
	CHECK(mood.Expressions(65) == Names{"idle", "whistle"});
	status.running.clear();
	mood.Update(status, 66);
	CHECK(mood.Expressions(66) == Names{"idle"});

	// A warning goes over everything, also a face that `emote` asked for.
	status.warnings = 1;
	status.face = "tired";
	mood.Update(status, 67);
	CHECK(mood.Expressions(69) == Names{"idle", "stress2"});
	CHECK(mood.Expressions(70.1) == Names{"idle", "tired"});
	status.face.clear();

	// The states stay below the command, and do not flicker at their limits.
	status.metrics.temperature = 71;
	status.metrics.memory = 24;
	status.metrics.battery = 5;
	status.activity = {8, "exec x"};
	mood.Update(status, 71);
	CHECK(mood.Expressions(71) == Names{"idle", "stress2", "tired", "hot", "serious"});
	status.metrics.temperature = 68;
	status.metrics.memory = 26;
	mood.Update(status, 80);
	CHECK(mood.Expressions(80) == Names{"idle", "stress2", "tired", "hot"});
	status.metrics.temperature = 10;
	status.metrics.memory = 9;
	status.metrics.battery.reset();
	mood.Update(status, 90);
	CHECK(mood.Expressions(90) == Names{"idle", "stress3", "cold"});

	status.face = "whistle";
	mood.Update(status, 91);
	CHECK(mood.Expressions(91) == Names{"idle", "whistle"});
}

TEST_CASE("terminals send keys as sequences") {
	KeyDecoder decoder;
	auto keys = decoder.Feed("a\x1b[A\x1b[3~\x1b[[B\x1b[1;5C\r\x7f\x03\x11");
	REQUIRE(keys.size() == 7);
	CHECK(keys[0].text == "a");
	CHECK(keys[1].kind == Key::Kind::UP);
	CHECK(keys[2].kind == Key::Kind::DELETE);
	CHECK(keys[3].kind == Key::Kind::ENTER);
	CHECK(keys[4].kind == Key::Kind::BACKSPACE);
	CHECK(keys[5].kind == Key::Kind::CANCEL);
	CHECK(keys[6].kind == Key::Kind::QUIT);
	CHECK(decoder.Feed("\xC4").empty());
	CHECK(decoder.Feed("\x81").at(0).text == "\xC4\x81");
	CHECK(decoder.Feed("\x1b").at(0).kind == Key::Kind::ESCAPE);
	for (const char *f1 : {"\x1b[[A", "\x1bOP", "\x1b[11~"})
		CHECK(decoder.Feed(f1).at(0).kind == Key::Kind::LISTEN);
	CHECK(decoder.Feed("\x1b[").empty());
	CHECK(decoder.Feed("B").at(0).kind == Key::Kind::DOWN);
}

TEST_CASE("buttons and media keys are no keyboard") {
	const std::string buttons = "N: Name=\"gpio-keys\"\nH: Handlers=kbd event1 \nB: EV=100003\n\n";
	const std::string media = "N: Name=\"USB KB Consumer\"\nH: Handlers=kbd event3 \nB: EV=1f\n\n";
	const std::string keyboard = "N: Name=\"USB KB\"\nH: Handlers=sysrq kbd event2 leds \nB: EV=120013\n\n";
	CHECK_FALSE(HasKeyboard(""));
	CHECK_FALSE(HasKeyboard(buttons + media));
	CHECK(HasKeyboard(buttons + media + keyboard));
}

TEST_CASE("a line is edited and recalled") {
	Input input;
	for (const char *c : {"a", "c"})
		input.Press(Text(c));
	input.Press({Key::Kind::LEFT, {}});
	input.Press(Text("\xC4\x81"));
	CHECK(input.Press({Key::Kind::ENTER, {}}));
	CHECK(input.Take() == "a\xC4\x81"
	                      "c");
	CHECK(input.Empty());
	input.Press({Key::Kind::UP, {}});
	input.Press({Key::Kind::UP, {}});
	input.Press({Key::Kind::HOME, {}});
	input.Press({Key::Kind::DELETE, {}});
	int cursor = -1;
	CHECK(input.Visible(10, cursor) == "\xC4\x81"
	                                   "c");
	CHECK(cursor == 0);
	input.Press({Key::Kind::END, {}});
	CHECK(input.Visible(2, cursor) == "c");
	CHECK(cursor == 1);
	input.Press({Key::Kind::DOWN, {}});
	CHECK(input.Empty());
	input.Press({Key::Kind::BACKSPACE, {}});
}

namespace {
	std::string Jpeg(int width, int height, unsigned char red) {
		std::vector<unsigned char> pixels(static_cast<std::size_t>(width * height * 3));
		for (std::size_t i = 0; i < pixels.size(); i += 3)
			pixels[i] = red;
		tjhandle handle = tj3Init(TJINIT_COMPRESS);
		tj3Set(handle, TJPARAM_SUBSAMP, TJSAMP_420);
		tj3Set(handle, TJPARAM_QUALITY, 95);
		unsigned char *data = nullptr;
		std::size_t size = 0;
		REQUIRE(tj3Compress8(handle, pixels.data(), width, 0, height, TJPF_RGB, &data, &size) == 0);
		std::string text(reinterpret_cast<char *>(data), size);
		tj3Free(data);
		tj3Destroy(handle);
		return text;
	}

	struct UiFixture {
		Settings settings;
		Sent sent;
		std::unique_ptr<PixelDisplay> display;
		std::unique_ptr<Ui> ui;
		bb::Status status;

		UiFixture() {
			settings.Read(Config("display.conf"), "display.conf");
			display =
			    std::make_unique<PixelDisplay>(std::make_unique<TestScreen>(settings.display.frame, sent), settings.display);
			ui = std::make_unique<Ui>(settings, Face(Config("face.txt"), settings.color, settings.display.background));
			ui->SetStatus(status, 0);
		}
		Ui::Action Type(const std::string &line) {
			for (const char c : line)
				ui->Press(Text(std::string(1, c)));
			return ui->Press({Key::Kind::ENTER, {}});
		}
		// Coloured pixels in the face or view, the subtitles, the typed line and the last command.
		std::vector<int> Areas(double now) {
			ui->Draw(*display, now);
			const auto count = [&](int top, int bottom) {
				int pixels = 0;
				for (int y = top; y < bottom; ++y)
					for (int x = 0; x < 800; ++x)
						for (const int layer : {0, 1}) {
							const Color c = display->Layer(layer).Pixel(x, y);
							pixels += c != kClear && c != settings.console && c != settings.display.background;
						}
				return pixels;
			};
			return {count(0, 350), count(350, 420), count(424, 446), count(448, 480)};
		}
	};
} // namespace

TEST_CASE("the display mode has the face, subtitles and two keyboard lines") {
	UiFixture f;
	auto areas = f.Areas(0.6);
	CHECK(areas[0] > 5000);
	CHECK(areas[1] == 0);
	CHECK(areas[2] > 0); // "no keyboard"
	CHECK(areas[3] == 0);
	const int no_keyboard = areas[2];
	f.ui->SetKeyboard(true);
	CHECK(f.Areas(0.6)[2] < no_keyboard);

	f.status.message = "hello";
	f.ui->SetStatus(f.status, 1);
	CHECK(f.Areas(1)[1] > 0);

	const auto action = f.Type("help");
	CHECK(action.kind == Ui::Action::Kind::RUN);
	CHECK(action.line == "help");
	f.ui->Ended("help", bb::Result::Ok(), true);
	CHECK(f.Areas(2)[3] > 0);

	// The output goes by, and BB's text is back.
	const int hello = f.Areas(2)[1];
	f.ui->Output("something much longer than hello", true, 2);
	CHECK(f.Areas(3)[1] > hello);
	CHECK(f.Areas(7)[1] == hello);
	f.ui->Output("of an older command", false, 7);
	CHECK(f.Areas(7)[1] == hello);
	// A page shows its own output, but not what a program says about it.
	f.Type("sensors ear");
	f.ui->Output("something much longer than hello", true, 8);
	CHECK(f.Areas(8)[1] == hello);
	f.Type("sensors ear --with spectrum");
	f.ui->Output("something much longer than hello", true, 9);
	CHECK(f.Areas(9)[1] > hello);

	f.ui->SetLost();
	CHECK(f.Areas(8)[1] > hello);
	// F1 listens, and leaves what is being typed.
	f.ui->Press(Text("a"));
	CHECK(f.ui->Press({Key::Kind::LISTEN, {}}).line == "listen");
	CHECK(f.ui->Press({Key::Kind::ENTER, {}}).line == "a");
	CHECK(f.ui->Press({Key::Kind::CANCEL, {}}).kind == Ui::Action::Kind::CANCEL);
	CHECK(f.ui->Press({Key::Kind::QUIT, {}}).kind == Ui::Action::Kind::QUIT);
}

TEST_CASE("only what changes is drawn and sent") {
	UiFixture f;
	const auto writes = [&](double from, double to) {
		const int before = f.sent.writes;
		for (double now = from; now < to; now += 0.05) {
			f.status.uptime = now;
			f.status.metrics.temperature = 40 + static_cast<int>(now * 7) % 5;
			f.ui->SetStatus(f.status, now);
			f.ui->Draw(*f.display, now);
			f.display->Show();
		}
		return f.sent.writes - before;
	};
	f.ui->SetKeyboard(true);
	writes(0, 0.4);
	CHECK(writes(0.55, 0.95) == 1); // the cursor
	CHECK(writes(1.05, 1.45) == 1);
	CHECK(writes(1.45, 2.65) <= 3); // the eyes stay open for 2.8 s
	f.status.message = "hello";
	CHECK(writes(2.65, 2.7) == 1);
	f.ui->Press(Text("a"));
	CHECK(writes(2.7, 2.75) == 1);
	CHECK(writes(2.75, 3.1) > 2); // a blink
}

TEST_CASE("tree and task views take the place of the face for a while") {
	UiFixture f;
	f.status.devices = {{0, "bb", "head", false, false, true, ""}, {1, "cam", "camera", true, true, false, "USB 1-2"}};
	f.status.activity = {1, "tree"};
	f.ui->SetStatus(f.status, 10);
	CHECK(f.ui->ShownView(10.5) == View::FACE); // a slow blink first
	CHECK(f.ui->ShownView(12) == View::TREE);
	const int tree = f.Areas(12)[0];
	CHECK(tree > 0);
	CHECK(tree < f.Areas(10.5)[0]);
	CHECK(f.ui->ShownView(9999) == View::TREE); // until it is left

	f.status.activity = {2, "task list"};
	f.ui->SetStatus(f.status, 30);
	CHECK(f.ui->ShownView(31) == View::TASK);
	CHECK(f.Areas(31)[0] > 0);
	f.ui->Press(Text("a"));
	CHECK(f.ui->ShownView(32) == View::TASK);
	f.ui->Press({Key::Kind::ESCAPE, {}}); // one view at a time
	CHECK(f.ui->ShownView(32) == View::TREE);
	f.ui->Press({Key::Kind::ESCAPE, {}});
	CHECK(f.ui->ShownView(32) == View::FACE);

	f.status.activity = {3, "tree"};
	f.ui->SetStatus(f.status, 40);
	CHECK(f.Type("exit").kind == Ui::Action::Kind::NONE);
	CHECK(f.ui->ShownView(42) == View::FACE);

	f.status.activity = {4, "tree"};
	f.ui->SetStatus(f.status, 50);
	f.status.activity = {5, "show hello"};
	f.ui->SetStatus(f.status, 52);
	CHECK(f.ui->ShownView(53) == View::TREE);
	f.status.activity = {6, "emote hot"};
	f.ui->SetStatus(f.status, 54);
	CHECK(f.ui->ShownView(56) == View::FACE);
}

TEST_CASE("pages show what BB is aware of, and lie on each other") {
	UiFixture f;
	const Key down{Key::Kind::PAGE_DOWN, {}}, up{Key::Kind::PAGE_UP, {}}, enter{Key::Kind::ENTER, {}};
	const Key escape{Key::Kind::ESCAPE, {}}, end{Key::Kind::END, {}};
	const auto command = [&f](const std::string &line, double now) {
		++f.status.activity.count;
		f.status.activity.line = line;
		f.ui->SetStatus(f.status, now);
	};
	// Pixels of a colour in the page.
	const auto pixels = [&f](Color color, double now) {
		f.ui->Draw(*f.display, now);
		int count = 0;
		for (int y = 0; y < 345; ++y)
			for (int x = 0; x < 800; ++x)
				count += f.display->Layer(1).Pixel(x, y) == color;
		return count;
	};
	const auto row = [&f](int y) { return f.display->Layer(1).Pixel(6, y) == f.settings.chosen; };
	command("help", 0); // what ran first is old news
	CHECK(f.ui->Query(1).empty());

	command("sensors", 1);
	CHECK(f.ui->ShownView(1) == View::SENSORS);
	CHECK(f.ui->Query(1) == "sensors raw");
	CHECK(pixels(f.settings.chosen, 1) == 0); // no answer yet
	bb::Awareness a;
	using State = bb::SensorLine::State;
	a.sensors = {{State::WORKS, "camera", "USB 1-2", "V_IMG", 5, 0.1, ""},
	             {State::WAITS, "virtual_camera", "", "V_IMG", {}, {}, ""}};
	f.ui->Answer("world raw", bb::WriteAwareness(a), bb::Result::Ok()); // to an older question
	CHECK(pixels(f.settings.chosen, 1) == 0);
	f.ui->Answer("sensors raw", bb::WriteAwareness(a), bb::Result::Ok("2 sensors"));
	CHECK(pixels(f.settings.chosen, 1) > 0);
	CHECK(pixels(f.settings.warning, 1) == 0);
	a.sensors[0].state = State::FAILS;
	a.sensors[0].note = "late";
	f.ui->Answer("sensors raw", bb::WriteAwareness(a), bb::Result::Ok("2 sensors"));
	CHECK(pixels(f.settings.warning, 1) > 100);

	// The choice stays with the name when the lines move.
	f.ui->Press(down);
	f.ui->Press(down);
	a.sensors.insert(a.sensors.begin(), {State::WORKS, "ear", "", "V_AUD", {}, {}, ""});
	f.ui->Answer("sensors raw", bb::WriteAwareness(a), bb::Result::Ok("3 sensors"));
	CHECK(f.ui->Press(enter).kind == Ui::Action::Kind::NONE);
	CHECK(f.ui->Query(2) == "sensors raw virtual_camera");
	bb::Awareness one;
	one.details = {{"state", "fails, late", true}, {"view", "V_IMG"}};
	f.ui->Answer("sensors raw virtual_camera", bb::WriteAwareness(one), bb::Result::Ok());
	CHECK(pixels(f.settings.warning, 2) > 100);
	f.ui->Press(enter); // nothing to open
	CHECK(f.ui->Query(2) == "sensors raw virtual_camera");

	// A command goes on top, and one that is open comes back.
	command("world camera", 3);
	CHECK(f.ui->Query(3) == "world raw camera");
	f.ui->Answer("world raw camera", {}, bb::Result::Error("no field 'camera'"));
	CHECK(pixels(f.settings.warning, 3) > 100);
	f.ui->Press(escape);
	CHECK(f.ui->Query(3) == "sensors raw virtual_camera");
	f.ui->Press(escape);
	CHECK(f.ui->Query(3) == "sensors raw");
	f.ui->Press(up);
	f.ui->Press(enter);
	CHECK(f.ui->Query(3) == "sensors raw camera");
	command("sensors", 4);
	CHECK(f.ui->Query(4) == "sensors raw");
	f.ui->Press(escape);
	CHECK(f.ui->ShownView(4) == View::FACE);

	// The page of what a program draws, and its picture over that.
	command("sensors eye --with edges", 4.5);
	CHECK(f.ui->Query(4.5) == "sensors raw eye");
	f.ui->ShowPicture({"edges  eye", Jpeg(64, 48, 100)}, 4.6);
	CHECK(f.ui->Query(4.6).empty());
	f.ui->Press({Key::Kind::ESCAPE, ""});
	CHECK(f.ui->Query(4.7) == "sensors raw eye");

	// End leaves all, but not while a line is typed.
	command("sensors", 5);
	command("processors", 5);
	f.ui->Press(Text("a"));
	f.ui->Press(end);
	CHECK(f.ui->ShownView(5) == View::PROCESSORS);
	f.ui->Press({Key::Kind::BACKSPACE, {}});
	f.ui->Press(end);
	CHECK(f.ui->ShownView(5) == View::FACE);
	CHECK(f.ui->Query(5).empty());
	f.Type("cli");
	f.ui->Press(end);
	CHECK_FALSE(f.ui->CommandLine());

	// A list that is longer than the page goes on at the next part, and the end of it stays the end.
	command("processors", 6);
	bb::Awareness many;
	for (int i = 0; i < 40; ++i)
		many.processors.push_back({"P" + std::to_string(i), i < 8, "V_IMG", "a", {}, {}, ""});
	f.ui->Answer("processors raw", bb::WriteAwareness(many), bb::Result::Ok());
	pixels(f.settings.chosen, 6);
	CHECK(row(8 + 28 + 20 + 10)); // the first line
	for (int i = 0; i < 50; ++i) {
		f.ui->Press(down);
		CHECK(pixels(f.settings.chosen, 6) > 0);
	}
	f.ui->Press(enter);
	CHECK(f.ui->Query(6) == "processors raw P39");
}

TEST_CASE("the pages of actuators, storage and communication devices") {
	UiFixture f;
	int count = 0;
	// Opens a page, gives it this answer, and counts the pixels of a colour in the lines of its list.
	const auto pixels = [&](const std::string &command, const bb::Awareness &a, Color color, int from, int to) {
		f.status.activity = {++count, command};
		f.ui->SetStatus(f.status, count);
		CHECK(f.ui->Query(count) == command + " raw");
		f.ui->Answer(command + " raw", bb::WriteAwareness(a), bb::Result::Ok());
		f.ui->Draw(*f.display, count);
		int found = 0;
		for (int y = 56 + from * 20; y < 56 + to * 20; ++y)
			for (int x = 0; x < 800; ++x)
				found += f.display->Layer(1).Pixel(x, y) == color;
		return found;
	};
	using State = bb::SensorLine::State;
	bb::ActuatorLine arm, leg;
	arm.state = State::WORKS;
	arm.name = "arm";
	arm.controller = "fcu";
	arm.actions = {{"A_MOT", "-1 to 1"}, {"wave", "slow, fast"}};
	leg.state = State::FAILS;
	leg.name = "leg";
	leg.note = "nothing connected";
	bb::Awareness a;
	a.actuators = {arm, leg};
	// An actuator has a line for each action, and they are chosen together.
	CHECK(pixels("actuators", a, f.settings.chosen, 0, 1) > 700 * 20 / 2);
	CHECK(pixels("actuators", a, f.settings.chosen, 1, 2) > 700 * 20 / 2);
	CHECK(pixels("actuators", a, f.settings.chosen, 2, 4) == 0);
	CHECK(pixels("actuators", a, f.settings.warning, 0, 2) == 0);
	CHECK(pixels("actuators", a, f.settings.warning, 2, 4) > 100);
	f.ui->Press({Key::Kind::PAGE_DOWN, {}});
	f.ui->Press({Key::Kind::ENTER, {}});
	CHECK(f.ui->Query(count) == "actuators raw leg");

	// The bar is as long as what is used, and orange when little is left.
	bb::StorageLine disk;
	disk.state = State::WORKS;
	disk.name = "disk";
	disk.used = 0.25;
	a = {};
	a.storage = {disk};
	const int quarter = pixels("storage", a, f.settings.color, 0, 1);
	a.storage[0].used = 0.5;
	const int half = pixels("storage", a, f.settings.color, 0, 1);
	CHECK(quarter > 500);
	CHECK(half > 1.8 * quarter);
	a.storage[0].low = true;
	CHECK(pixels("storage", a, f.settings.color, 0, 1) == 0);
	CHECK(pixels("storage", a, f.settings.warning, 0, 1) > half);

	bb::LinkLine cable;
	cable.state = State::WORKS;
	cable.name = "network";
	a = {};
	a.links = {cable};
	const int none = pixels("communication", a, f.settings.color, 0, 1);
	a.links[0].traffic.past.assign(60, 1000);
	CHECK(pixels("communication", a, f.settings.color, 0, 1) > none + 200);
}

TEST_CASE("the page of a sensor shows its newest view") {
	UiFixture f;
	f.status.activity = {1, "sensors eye"};
	f.ui->SetStatus(f.status, 1);
	const auto answer = [&](const bb::Awareness &a) {
		f.ui->Answer("sensors raw eye", bb::WriteAwareness(a), bb::Result::Ok("0.1 s ago"));
		f.ui->Draw(*f.display, 1);
	};
	const auto count = [&](auto &&test) {
		int pixels = 0;
		for (int y = 36; y < 320; ++y)
			for (int x = 0; x < 800; ++x)
				pixels += test(f.display->Layer(1).Pixel(x, y));
		return pixels;
	};
	bb::Awareness a;
	a.details = {{"state", "works"}};
	a.picture = Jpeg(640, 480, 250);
	answer(a);
	const auto red = [](Color c) { return (c >> 16 & 0xFF) > 240 && (c & 0xFFFF) < 0x1010; };
	CHECK(count(red) > 300 * 220);
	a.picture = Jpeg(640, 480, 100);
	answer(a);
	CHECK(count(red) == 0);
	CHECK(count([](Color c) { return (c >> 16 & 0xFF) > 90 && (c & 0xFFFF) < 0x1010; }) > 300 * 220);
	a.picture = "damaged";
	answer(a);
	CHECK(count([&](Color c) { return c == f.settings.warning; }) > 100);

	// A louder sound is a higher wave, and no sound is none.
	a.picture.clear();
	const auto wave = [&](std::optional<double> level) {
		a.wave.seconds = 10;
		a.wave.levels.assign(400, level);
		a.wave.speech.assign(400, 0);
		answer(a);
		return count([&](Color c) { return c == f.settings.color; });
	};
	const int none = wave({}), quiet = wave(-60), loud = wave(-10);
	CHECK(none < 1000);
	CHECK(quiet > none + 784 * 3);
	CHECK(loud > 3 * quiet);

	a.wave = {};
	bb::FieldLine number;
	number.path = "voltage";
	number.value = "12.1";
	number.kind = bb::FieldLine::Kind::NUMBER;
	a.fields = {number};
	answer(a);
	const int plain = count([&](Color c) { return c == f.settings.color; });
	a.fields[0].past.assign(120, 12.1);
	answer(a);
	CHECK(count([&](Color c) { return c == f.settings.color; }) > plain + 500);
}

TEST_CASE("the page of a field has a graph with the limits of warnings") {
	UiFixture f;
	f.status.activity = {1, "world light"};
	f.ui->SetStatus(f.status, 1);
	bb::Awareness a;
	a.details = {{"value", "25 %"}, {"old", "after 3 s"}};
	// The rows with more than `least` pixels of a colour.
	const auto rows = [&](Color color, int least) {
		f.ui->Answer("world raw light", bb::WriteAwareness(a), bb::Result::Ok());
		f.ui->Draw(*f.display, 1);
		std::vector<int> found;
		for (int y = 40; y < 320; ++y) {
			int count = 0;
			for (int x = 0; x < 800; ++x)
				count += f.display->Layer(1).Pixel(x, y) == color;
			if (count > least)
				found.push_back(y);
		}
		return found;
	};
	bb::FieldLine light;
	light.kind = bb::FieldLine::Kind::NUMBER;
	light.path = "light";
	light.past.assign(600, 25);
	a.fields = {light};
	CHECK(rows(f.settings.color, 600).size() == 2); // a flat line
	CHECK(rows(f.settings.warning, 200).empty());
	a.limits = {{10, "dark: < 10"}};
	const auto line = rows(f.settings.color, 600), limit = rows(f.settings.warning, 300);
	REQUIRE(line.size() == 2);
	REQUIRE(limit.size() == 2);
	CHECK(limit[0] > line[0] + 50);                                 // it is lower
	for (const double value : {0.0, -1e9, 1e9, 1e-7, 123456.789}) { // any number has a scale
		a.fields[0].past.assign(600, value);
		a.limits.clear();
		CHECK(rows(f.settings.color, 500).size() == 2);
	}
	a.fields[0].past.assign(600, {});
	CHECK(rows(f.settings.color, 200).empty());

	a.fields[0].kind = bb::FieldLine::Kind::FLAG;
	a.fields[0].past.assign(600, 1);
	CHECK(rows(f.settings.color, 700).size() > 20); // yes all the time
}

TEST_CASE("the last minute of a field is drawn beside it") {
	UiFixture f;
	f.status.activity = {1, "world"};
	f.ui->SetStatus(f.status, 1);
	bb::FieldLine light, motion;
	light.kind = bb::FieldLine::Kind::NUMBER;
	light.path = "light";
	motion.kind = bb::FieldLine::Kind::FLAG;
	motion.path = "motion";
	light.past.resize(120);
	motion.past.resize(120, 0);
	const auto drawn = [&](double now) {
		bb::Awareness a;
		a.fields = {light, motion};
		f.ui->Answer("world raw", bb::WriteAwareness(a), bb::Result::Ok());
		f.ui->Draw(*f.display, now);
		std::vector<int> count(2);
		for (int y = 56; y < 96; ++y)
			for (int x = 400; x < 800; ++x)
				count[y < 76 ? 0 : 1] += f.display->Layer(1).Pixel(x, y) == f.settings.color;
		return count;
	};
	CHECK(drawn(1) == std::vector<int>{0, 0});
	light.past[60] = 20; // and the same since then
	motion.past[30] = 1;
	const auto some = drawn(1);
	CHECK(some[0] > 100);
	CHECK(some[1] > 14);
	CHECK(some[1] < 100);
	light.past[90] = 60;
	CHECK(drawn(1)[0] > some[0] + 5);
}

TEST_CASE("a picture takes the place of the face") {
	UiFixture f;
	f.Areas(1);
	f.ui->ShowPicture({"eye  12:00:00", Jpeg(640, 480, 250)}, 2);
	CHECK(f.ui->ShownView(2) == View::PICTURE);
	CHECK(f.Areas(2)[0] > 440 * 320);
	const Color middle = f.display->Layer(0).Pixel(400, 170);
	CHECK((middle >> 16 & 0xFF) > 240); // red, so the colours are in the right order
	CHECK((middle & 0xFFFF) < 0x1010);
	CHECK(f.Areas(2)[1] < 3 * 450); // it ends above the subtitles
	f.ui->ShowPicture({"eye  12:00:01", Jpeg(640, 480, 100)}, 3);
	f.Areas(3);
	CHECK((f.display->Layer(0).Pixel(400, 170) >> 16 & 0xFF) < 110);

	f.ui->Press({Key::Kind::ESCAPE, {}});
	f.Areas(4);
	CHECK(f.ui->ShownView(4) == View::FACE);
	CHECK((f.display->Layer(0).Pixel(400, 170) & 0xFFFFFF) != 0x640000);
	f.ui->ShowPicture({"eye", Jpeg(64, 48, 100)}, 5);
	f.status.activity = {9, "emote"};
	f.ui->SetStatus(f.status, 6);
	CHECK(f.ui->ShownView(6) == View::FACE);
	f.ui->ShowPicture({"eye", "damaged"}, 7); // says so
	CHECK(f.Areas(7)[0] > 0);
}

TEST_CASE("cli opens the command line and exit gives the face back") {
	UiFixture f;
	CHECK(f.Type("exit").kind == Ui::Action::Kind::NONE);
	CHECK(f.Type("cli").kind == Ui::Action::Kind::NONE);
	CHECK(f.ui->CommandLine());
	CHECK(f.Type(" task list ").line == "task list");
	const int before = f.Areas(2)[0];
	f.ui->Output("op.1 succeeded", true, 2);
	f.ui->Ended("task list", bb::Result::Error("broken"), true);
	CHECK(f.Areas(2)[0] > before);
	for (int i = 0; i < 2000; ++i)
		f.ui->Output("line " + std::to_string(i), true, 3);
	f.ui->Press({Key::Kind::PAGE_UP, {}});
	f.Areas(3);
	CHECK(f.Type("exit").kind == Ui::Action::Kind::NONE);
	CHECK_FALSE(f.ui->CommandLine());
}
