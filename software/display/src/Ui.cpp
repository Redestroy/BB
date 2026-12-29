#include "Ui.h"

#include <algorithm>
#include <cmath>

#include "bb/Text.h"

namespace bb::display {
	namespace {
		constexpr int kMargin = 4;                 // frame pixels
		constexpr int kSubtitleLines = 2;          // on one page
		constexpr int kLeading = 2;                // frame pixels between two lines
		constexpr double kViewDelay = 1.2;         // s in which the face still reacts to the command
		constexpr std::size_t kMostOutput = 60;    // lines of a command in the subtitles
		constexpr std::size_t kMostPrinted = 1000; // lines in command line mode

		Color Dim(Color color) {
			return kBlack | (color >> 1 & 0x7F7F7F);
		}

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
		return connected_ && now >= view_from_ && now < view_until_ ? view_ : View::FACE;
	}

	Ui::Action Ui::Press(const Key &key, double now) {
		using Kind = Action::Kind;
		keyboard_ = true;
		if (key.kind == Key::Kind::QUIT)
			return {Kind::QUIT, {}};
		if (key.kind == Key::Kind::CANCEL) {
			input_.Clear();
			return {Kind::CANCEL, {}};
		}
		const bool closed = now < view_until_;
		view_until_ = 0; // any key gives the face back
		if (key.kind == Key::Kind::ESCAPE) {
			if (!closed)
				input_.Clear();
			output_.clear();
			return {};
		}
		if (command_line_ && (key.kind == Key::Kind::PAGE_UP || key.kind == Key::Kind::PAGE_DOWN)) {
			scrolled_ = std::max(0, scrolled_ + (key.kind == Key::Kind::PAGE_UP ? 10 : -10));
			return {};
		}
		scrolled_ = 0;
		if (!input_.Press(key))
			return {};

		const std::string line = Trim(input_.Take());
		if (command_line_)
			Print("> " + line);
		if (line.empty())
			return {};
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
			else
				last_ = "exit: this is the display already";
			return {};
		}
		typed_ = line;
		output_.clear();
		last_ = line + " ...";
		return {Kind::RUN, line};
	}

	void Ui::SetStatus(const Status &status, double now) {
		if (status.message != status_.message || !connected_) {
			message_since_ = now;
			output_.clear(); // the newest text counts
		}
		connected_ = true;
		status_ = status;
		if (mood_.Update(status, now))
			if (const View *view = FindCommand(settings_.views, mood_.Command()); view && *view != View::FACE) {
				view_ = *view;
				view_from_ = now + (FindCommand(settings_.faces, mood_.Command()) ? kViewDelay : 0);
				view_until_ = view_from_ + settings_.view_time;
			}
	}

	void Ui::Output(const std::string &line, bool last, double now) {
		if (command_line_) {
			Print(line);
			return;
		}
		if (!last || FindCommand(settings_.views, typed_)) // the view shows it
			return;
		if (output_.empty())
			output_since_ = now;
		if (output_.size() < kMostOutput)
			output_.push_back(line);
	}

	void Ui::Ended(const std::string &command, const Result &result, bool last) {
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

	void Ui::Draw(PixelDisplay &display, double now) {
		Image &picture = display.Layer(0), &text = display.Layer(1);
		picture.Fill(kClear);
		text.Fill(kClear);
		if (command_line_) {
			DrawCommandLine(text, now);
			return;
		}
		const Font &font = Font::Large();
		const int line = font.Height() + kLeading, width = text.Width(), columns = (width - 2 * kMargin) / font.Width();

		// The typed line and the last command.
		int y = text.Height() - kMargin / 2 - 2 * line;
		const int left = (width - columns * font.Width()) / 2;
		if (keyboard_) {
			int cursor = 0;
			const std::string typed = input_.Visible(columns - 2, cursor);
			text.DrawText({left, y}, "> " + typed, font, settings_.color);
			if (std::fmod(now, 1.0) < 0.5)
				text.FillRect({left + (cursor + 2) * font.Width(), y + font.Height() - 1, font.Width(), 2}, settings_.color);
		} else
			text.DrawText({left, y}, "no keyboard", font, Dim(settings_.color));
		// A long command must not push its result off the screen.
		std::string last = last_;
		if (last.compare(0, typed_.size() + 2, typed_ + ": ") == 0) {
			const std::string result = last.substr(typed_.size());
			const int room = columns - static_cast<int>(Characters(result).size());
			last = Shorten(typed_, std::max(columns / 2, room)) + result;
		}
		text.DrawText({left, y + line}, Shorten(last, columns), font, Dim(settings_.color));

		y -= kMargin + kSubtitleLines * line;
		DrawSubtitles(text, {left, y, columns * font.Width(), kSubtitleLines * line}, now);

		const Rect area{0, 0, width, y};
		const View view = ShownView(now);
		if (view == View::FACE)
			DrawFace(picture, area, now);
		else
			DrawView(text, area, view, now);
	}

	void Ui::DrawFace(Image &image, const Rect &area, double now) {
		face_.Wear(connected_ ? mood_.Expressions(now) : std::vector<std::string>{"idle", "asleep"}, now);
		const Size size = face_.GetSize();
		const int scale = std::max(1, std::min(area.width / size.width, area.height / size.height));
		image.Draw({area.x + (area.width - size.width * scale) / 2, area.y + (area.height - size.height * scale) / 2},
		           face_.Draw(now), scale);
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
			image.DrawText({area.x + (area.width - width) / 2, y}, lines[i], font, settings_.color);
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

	void Ui::DrawView(Image &image, const Rect &area, View view, double now) const {
		const Font &font = Font::Small();
		const std::vector<Line> lines = view == View::TREE ? TreeLines() : TaskLines();
		const int columns = (area.width - 2 * kMargin) / font.Width(), top = area.y + kMargin + font.Height() + 4;
		const auto rows = static_cast<std::size_t>(std::max(1, (area.y + area.height - top) / font.Height()));
		const std::size_t page = Page(lines.size(), rows, now - view_from_, settings_.page_time);
		std::string title = view == View::TREE ? "devices" : "task";
		if (lines.size() > rows)
			title += " " + std::to_string(page + 1) + "/" + std::to_string((lines.size() + rows - 1) / rows);
		image.DrawText({area.x + kMargin, area.y + kMargin}, title, font, settings_.color);
		image.FillRect({area.x + kMargin, top - 4, area.width - 2 * kMargin, 1}, Dim(settings_.color));
		int y = top;
		for (std::size_t i = page * rows; i < std::min(lines.size(), (page + 1) * rows); ++i, y += font.Height())
			image.DrawText({area.x + kMargin, y}, Shorten(lines[i].text, columns), font,
			               lines[i].dim ? Dim(settings_.color) : settings_.color);
	}

	void Ui::DrawCommandLine(Image &image, double now) const {
		const Font &font = Font::Small();
		const int columns = (image.Width() - 2 * kMargin) / font.Width();
		const int rows = (image.Height() - 2 * kMargin) / font.Height() - 1; // the last one is for typing
		std::vector<std::string> lines;
		for (const std::string &line : printed_)
			for (std::string &part : Wrap(line, columns))
				lines.push_back(std::move(part));
		const int count = static_cast<int>(lines.size());
		const int first = std::max(0, count - rows - std::min(scrolled_, std::max(0, count - rows)));
		int y = kMargin;
		for (int i = first; i < std::min(count, first + rows); ++i, y += font.Height())
			image.DrawText({kMargin, y}, lines[static_cast<std::size_t>(i)], font, settings_.color);
		int cursor = 0;
		const std::string typed = input_.Visible(columns - 2, cursor);
		image.DrawText({kMargin, y}, "> " + typed, font, settings_.color);
		if (std::fmod(now, 1.0) < 0.5)
			image.FillRect({kMargin + (cursor + 2) * font.Width(), y + font.Height() - 1, font.Width(), 1}, settings_.color);
	}
} // namespace bb::display
