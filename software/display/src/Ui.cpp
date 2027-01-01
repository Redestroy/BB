#include "Ui.h"

#include <algorithm>
#include <cmath>
#include <exception>

#include "bb/Jpeg.h"
#include "bb/Text.h"

namespace bb::display {
	namespace {
		constexpr int kMargin = 8;                 // frame pixels
		constexpr int kSubtitleLines = 2;          // on one page
		constexpr int kLeading = 4;                // frame pixels between two lines
		constexpr double kViewDelay = 1.2;         // s in which the face still reacts to the command
		constexpr std::size_t kMostOutput = 60;    // lines of a command in the subtitles
		constexpr std::size_t kMostPrinted = 1000; // lines in command line mode

		// Which page of `count` lines, `size` at a time, is shown after `age` seconds.
		std::size_t Page(std::size_t count, std::size_t size, double age, double page_time) {
			const std::size_t pages = std::max<std::size_t>(1, (count + size - 1) / size);
			return static_cast<std::size_t>(std::max(0.0, age) / page_time) % pages;
		}

		std::string Trim(const std::string &text) {
			const std::size_t start = text.find_first_not_of(' ');
			return start == std::string::npos ? "" : text.substr(start, text.find_last_not_of(' ') - start + 1);
		}
	} // namespace

	View Ui::ShownView(double now) const {
		return connected_ && !views_.empty() && now >= views_.back().from ? views_.back().view : View::FACE;
	}

	void Ui::Open(OpenView view) {
		const auto same = [&view](const OpenView &o) {
			return o.view == view.view && (!o.page || o.page->Words() == view.page->Words());
		};
		// One that is open already comes back, and those over it go.
		if (const auto found = std::find_if(views_.begin(), views_.end(), same); found != views_.end()) {
			found->from = view.from;
			views_.erase(found + 1, views_.end());
		} else
			views_.push_back(std::move(view));
		++revision_;
	}

	std::string Ui::Query(double now) const {
		return !command_line_ && ShownView(now) != View::FACE && views_.back().page ? views_.back().page->Query() : "";
	}

	void Ui::Answer(const std::string &query, const std::vector<std::string> &lines, const Result &result) {
		if (!views_.empty() && views_.back().page && views_.back().page->Query() == query)
			revision_ += views_.back().page->Answer(lines, result);
	}

	Ui::Action Ui::Press(const Key &key) {
		using Kind = Action::Kind;
		++revision_;
		keyboard_ = true;
		if (key.kind == Key::Kind::QUIT)
			return {Kind::QUIT, {}};
		if (key.kind == Key::Kind::CANCEL) {
			input_.Clear();
			return {Kind::CANCEL, {}};
		}
		if (key.kind == Key::Kind::ESCAPE) {
			input_.Clear();
			output_.clear();
			if (!command_line_ && !views_.empty())
				views_.pop_back();
			return {};
		}
		if (key.kind == Key::Kind::END && input_.Empty()) {
			output_.clear();
			command_line_ = false;
			views_.clear();
			return {};
		}
		if (command_line_ && (key.kind == Key::Kind::PAGE_UP || key.kind == Key::Kind::PAGE_DOWN)) {
			scrolled_ = std::max(0, scrolled_ + (key.kind == Key::Kind::PAGE_UP ? 10 : -10));
			return {};
		}
		if (const int step = (key.kind == Key::Kind::PAGE_DOWN) - (key.kind == Key::Kind::PAGE_UP); step) {
			if (!views_.empty() && views_.back().page)
				views_.back().page->Move(step);
			return {};
		}
		scrolled_ = 0;
		if (key.kind == Key::Kind::LISTEN) { // what is being typed stays
			if (command_line_)
				Print("> listen");
			return Start("listen");
		}
		if (!input_.Press(key))
			return {};

		const std::string line = Trim(input_.Take());
		if (command_line_)
			Print("> " + line);
		if (line.empty()) {
			if (!command_line_ && !views_.empty() && views_.back().page)
				if (const std::string words = views_.back().page->Chosen(); !words.empty()) {
					const View view = views_.back().view;
					Open({view, views_.back().from, AwarenessPage(view, words)});
				}
			return {};
		}
		if (line == "cli" && !command_line_) {
			command_line_ = true;
			if (printed_.empty())
				Print("BB command line. 'help' lists the commands, 'exit' goes back to the face.");
			return {};
		}
		if (line == "exit" || line == "cli") {
			if (command_line_ && line == "exit")
				command_line_ = false;
			else if (command_line_)
				Print("this is the command line; 'exit' leaves it");
			else if (!views_.empty()) {
				views_.clear();
				last_ = "exit: ok";
			} else
				last_ = "exit: this is the face already";
			return {};
		}
		return Start(line);
	}

	Ui::Action Ui::Start(const std::string &line) {
		typed_ = line;
		output_.clear();
		last_ = line + " ...";
		return {Action::Kind::RUN, line};
	}

	void Ui::SetKeyboard(bool connected) {
		revision_ += connected != keyboard_;
		keyboard_ = connected;
	}

	void Ui::SetLost() {
		revision_ += connected_;
		connected_ = false;
	}

	void Ui::SetStatus(const Status &status, double now) {
		if (status.message != status_.message || !connected_) {
			message_since_ = now;
			output_.clear(); // the newest text counts
		}
		// The time and the measurements change all the time, and are not in any text.
		const auto shown = [](Status s) {
			s.uptime = 0;
			s.metrics = {};
			return WriteStatus(s);
		};
		revision_ += !connected_ || shown(status) != shown(status_);
		connected_ = true;
		status_ = status;
		if (!mood_.Update(status, now))
			return;
		static const std::map<std::string, View> emote{{"emote", View::FACE}};
		if (FindCommand(emote, mood_.Command()))
			views_.clear();
		else if (const View *view = FindCommand(settings_.views, mood_.Command()); view && *view != View::FACE) {
			const std::string command = Trim(mood_.Command());
			OpenView open{*view, now + (FindCommand(settings_.faces, command) ? kViewDelay : 0), {}};
			if (*view == View::SENSORS || *view == View::PROCESSORS || *view == View::WORLD)
				// What a program draws comes as a picture, over the page of what it is about.
				open.page.emplace(
				    *view, Trim(command.substr(0, command.find(" --with")).substr(std::min(command.find(' '), command.size()))));
			Open(std::move(open));
		}
	}

	void Ui::ShowPicture(const ShownPicture &picture, double now) {
		const Rect area = PictureArea(settings_.display.frame);
		picture_ = {};
		caption_ = CleanLine(picture.caption);
		try {
			const ColorImage from = ReadColor(picture.jpeg, area.width, area.height);
			picture_ = Image(from.width, from.height);
			std::copy(from.pixels.begin(), from.pixels.end(), picture_.Row(0));
		} catch (const std::exception &e) {
			caption_ += std::string("  ") + e.what();
		}
		Open({View::PICTURE, now, {}});
		face_drawn_.clear(); // draw it, also in place of another picture
	}

	void Ui::Output(const std::string &line, bool last, double now) {
		++revision_;
		if (command_line_) {
			Print(line);
			return;
		}
		// A view shows it already, other than what a program says.
		if (!last || (FindCommand(settings_.views, typed_) && typed_.find(" --with ") == std::string::npos))
			return;
		if (output_.empty())
			output_since_ = now;
		if (output_.size() < kMostOutput)
			output_.push_back(line);
	}

	void Ui::Ended(const std::string &command, const Result &result, bool last) {
		++revision_;
		if (last)
			last_ = command + ": " + (result.ok ? "ok" : "error") + (result.message.empty() ? "" : ", " + result.message);
		if (command_line_ && (!result.ok || !result.message.empty()))
			Print((result.ok ? "" : "error: ") + result.message);
	}

	void Ui::Print(const std::string &text) {
		for (const std::string &line : CleanLines(text))
			printed_.push_back(line);
		if (printed_.size() > kMostPrinted)
			printed_.erase(printed_.begin(), printed_.end() - static_cast<std::ptrdiff_t>(kMostPrinted));
	}

	std::vector<double> Ui::TextKey(double now) const {
		const auto page = [&](double since) { return std::floor((now - since) / settings_.page_time); };
		return {static_cast<double>(revision_),
		        std::fmod(now, 1.0) < 0.5 ? 1.0 : 0.0,
		        static_cast<double>(ShownView(now)),
		        page(message_since_),
		        page(output_since_),
		        page(views_.empty() ? 0 : views_.back().from)};
	}

	void Ui::Draw(PixelDisplay &display, double now) {
		if (std::vector<double> key = TextKey(now); key != text_drawn_) {
			Image &text = display.Layer(1);
			text.Fill(kClear);
			if (command_line_)
				DrawCommandLine(text, now);
			else
				DrawText(text, now);
			text_drawn_ = std::move(key);
		}

		std::vector<const void *> shown;
		const bool visible = !command_line_ && ShownView(now) == View::FACE;
		const bool looking = !command_line_ && ShownView(now) == View::PICTURE;
		if (visible) {
			face_.Wear(connected_ ? mood_.Expressions(now) : std::vector<std::string>{"idle", "asleep"}, now);
			shown = face_.Shown(now);
		}
		// So that no face differs from nothing drawn yet, and a picture from both.
		shown.push_back(visible ? static_cast<const void *>(this) : looking ? &picture_ : nullptr);
		if (shown == face_drawn_)
			return;
		Image &picture = display.Layer(0);
		picture.Fill(kClear);
		if (visible)
			face_.Draw(picture, PictureArea(picture.GetSize()), now);
		else if (looking) {
			const Rect area = PictureArea(picture.GetSize());
			picture.Draw({area.x + (area.width - picture_.Width()) / 2, area.y + (area.height - picture_.Height()) / 2},
			             picture_);
		}
		face_drawn_ = std::move(shown);
	}

	Rect Ui::PictureArea(Size size) {
		const int lines = 2 * (Font::Small().Height() + kLeading) + kMargin;
		const int subtitles = kSubtitleLines * (Font::Large().Height() + kLeading) + kMargin;
		return {kMargin, kMargin, size.width - 2 * kMargin, size.height - lines - subtitles - kMargin};
	}

	void Ui::DrawText(Image &text, double now) {
		// The typed line and the last command, on a darker strip.
		const Font &font = Font::Small();
		const int line = font.Height() + kLeading, columns = (text.Width() - 2 * kMargin) / font.Width();
		int y = text.Height() - 2 * line - kMargin;
		text.FillRect({0, y - kMargin / 2, text.Width(), text.Height()}, settings_.console);
		if (keyboard_) {
			int cursor = 0;
			const std::string typed = input_.Visible(columns - 2, cursor);
			DrawLabel(text, {kMargin, y}, "> " + typed, font, settings_.text);
			if (std::fmod(now, 1.0) < 0.5)
				text.FillRect({kMargin + (cursor + 2) * font.Width(), y + font.Height() - 2, font.Width(), 3}, settings_.text);
		} else
			DrawLabel(text, {kMargin, y}, "no keyboard", font, Dim(settings_.text));
		// A long command must not push its result off the screen.
		std::string last = last_;
		if (last.compare(0, typed_.size() + 2, typed_ + ": ") == 0) {
			const std::string result = last.substr(typed_.size());
			const int room = columns - static_cast<int>(Characters(result).size());
			last = Shorten(typed_, std::max(columns / 2, room)) + result;
		}
		DrawLabel(text, {kMargin, y + line}, Shorten(last, columns), font, Dim(settings_.text));

		const int subtitles = kSubtitleLines * (Font::Large().Height() + kLeading);
		y -= kMargin + subtitles;
		DrawSubtitles(text, {kMargin, y, text.Width() - 2 * kMargin, subtitles}, now);

		if (const View view = ShownView(now); view != View::FACE)
			DrawView(text, PictureArea(text.GetSize()), view, now);
	}

	void Ui::DrawLabel(Image &image, Point at, const std::string &text, const Font &font, Color color) const {
		image.DrawText(at, text, font, color, settings_.outline, &font == &Font::Large() ? 2 : 1);
	}

	void Ui::DrawSubtitles(Image &image, const Rect &area, double now) const {
		const Font &font = Font::Large();
		const int columns = area.width / font.Width();
		const auto wrap = [columns](const std::vector<std::string> &from) {
			std::vector<std::string> lines;
			for (const std::string &line : from)
				for (std::string &part : Wrap(line, columns))
					lines.push_back(std::move(part));
			return lines;
		};
		std::vector<std::string> lines;
		double since = message_since_;
		if (!connected_)
			lines = wrap({"BB's agent is not running"});
		else {
			// The output of a typed command goes by once, page after page. Then the agent's text is back.
			lines = wrap(output_);
			since = output_since_;
			const std::size_t pages = (lines.size() + kSubtitleLines - 1) / kSubtitleLines;
			if (now >= output_since_ + static_cast<double>(pages) * settings_.page_time) {
				lines = status_.message.empty() ? std::vector<std::string>() : wrap(CleanLines(status_.message));
				since = message_since_;
			}
		}
		const std::size_t first = Page(lines.size(), kSubtitleLines, now - since, settings_.page_time) * kSubtitleLines;
		const std::size_t end = std::min(lines.size(), first + kSubtitleLines);
		int y = area.y + (area.height - static_cast<int>(end - first) * (font.Height() + kLeading)) / 2;
		for (std::size_t i = first; i < end; ++i, y += font.Height() + kLeading) {
			const int width = static_cast<int>(Characters(lines[i]).size()) * font.Width();
			DrawLabel(image, {area.x + (area.width - width) / 2, y}, lines[i], font, settings_.text);
		}
	}

	std::vector<Ui::Line> Ui::TreeLines() const {
		std::vector<Line> lines;
		std::size_t width = 0;
		const auto name = [](const DeviceStatus &d) {
			return std::string(static_cast<std::size_t>(std::max(d.depth, 0)) * 2, ' ') + d.name;
		};
		for (const DeviceStatus &d : status_.devices)
			width = std::max(width, name(d).size());
		for (const DeviceStatus &d : status_.devices) {
			std::string line = name(d);
			line.resize(width + 2, ' ');
			lines.push_back({line + d.detail, !d.available});
		}
		return lines;
	}

	std::vector<Ui::Line> Ui::TaskLines() const {
		const TaskStatus &t = status_.task;
		std::vector<Line> lines;
		lines.push_back({std::string("state   ") + Name(t.state) + (t.set.empty() ? ", no tasks loaded" : ", " + t.set)});
		for (std::size_t i = 0; i < t.path.size(); ++i)
			lines.push_back({(i ? std::string("        ") : std::string("task    ")) + std::string(i * 2, ' ') + t.path[i]});
		if (!t.action.empty())
			lines.push_back(
			    {"step    " + (t.steps ? std::to_string(t.step) + "/" + std::to_string(t.steps) + "  " : "") + t.action});
		lines.push_back({"done    " + std::to_string(t.succeeded) + " ok, " + std::to_string(t.failed) + " failed, " +
		                 std::to_string(t.waiting) + " waiting"});
		if (!t.last_result.empty())
			lines.push_back({"result  " + t.last_result});
		for (std::size_t i = 0; i < status_.task_output.size(); ++i)
			lines.push_back({(i ? "        " : "output  ") + status_.task_output[i], true});
		return lines;
	}

	void Ui::DrawView(Image &image, const Rect &area, View view, double now) {
		const Font &font = Font::Small();
		if (view == View::PICTURE) { // which is on the layer below
			DrawLabel(image, {area.x, area.y}, Shorten(caption_, area.width / font.Width()), font, settings_.text);
			return;
		}
		if (views_.back().page) {
			views_.back().page->Draw(image, area, settings_);
			return;
		}
		const std::vector<Line> lines = view == View::TREE ? TreeLines() : TaskLines();
		const int columns = area.width / font.Width(), top = area.y + font.Height() + kMargin;
		const auto rows = static_cast<std::size_t>(std::max(1, (area.y + area.height - top) / font.Height()));
		const std::size_t page = Page(lines.size(), rows, now - views_.back().from, settings_.page_time);
		std::string title = view == View::TREE ? "devices" : "task";
		if (lines.size() > rows)
			title += " " + std::to_string(page + 1) + "/" + std::to_string((lines.size() + rows - 1) / rows);
		DrawLabel(image, {area.x, area.y}, title, font, settings_.color);
		image.FillRect({area.x, top - 5, area.width, 2}, Dim(settings_.color));
		int y = top;
		for (std::size_t i = page * rows; i < std::min(lines.size(), (page + 1) * rows); ++i, y += font.Height())
			DrawLabel(image, {area.x, y}, Shorten(lines[i].text, columns), font,
			          lines[i].dim ? Dim(settings_.text) : settings_.text);
	}

	void Ui::DrawCommandLine(Image &image, double now) const {
		const Font &font = Font::Small();
		const int columns = (image.Width() - 2 * kMargin) / font.Width();
		const int rows = (image.Height() - 2 * kMargin) / font.Height() - 1; // the last one is for typing
		image.Fill(settings_.console);
		std::vector<std::string> lines;
		for (const std::string &line : printed_)
			for (std::string &part : Wrap(line, columns))
				lines.push_back(std::move(part));
		const int count = static_cast<int>(lines.size());
		const int first = std::max(0, count - rows - std::min(scrolled_, std::max(0, count - rows)));
		int y = kMargin;
		for (int i = first; i < std::min(count, first + rows); ++i, y += font.Height())
			DrawLabel(image, {kMargin, y}, lines[static_cast<std::size_t>(i)], font, settings_.text);
		int cursor = 0;
		const std::string typed = input_.Visible(columns - 2, cursor);
		DrawLabel(image, {kMargin, y}, "> " + typed, font, settings_.text);
		if (std::fmod(now, 1.0) < 0.5)
			image.FillRect({kMargin + (cursor + 2) * font.Width(), y + font.Height() - 2, font.Width(), 3}, settings_.text);
	}
} // namespace bb::display
