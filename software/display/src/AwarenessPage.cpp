#include "AwarenessPage.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>

#include "bb/Jpeg.h"
#include "bb/Text.h"

namespace bb::display {
	namespace {
		constexpr int kGap = 2;        // characters between two columns
		constexpr int kIndent = 2;     // for the mark before a line
		constexpr int kLeast = 6;      // characters, below which a column is left out
		constexpr int kNameWidth = 13; // of the details

		const char *CommandOf(View view) {
			return view == View::SENSORS ? "sensors" : view == View::PROCESSORS ? "processors" : "world";
		}

		std::string Decimal(double value, int digits) {
			std::ostringstream text;
			text.imbue(std::locale::classic());
			text << std::fixed << std::setprecision(digits) << value;
			return text.str();
		}

		std::string Seconds(double age) {
			return Decimal(std::max(0.0, age), age < 10 ? 1 : 0) + " s";
		}

		std::string Ago(const std::optional<double> &age) {
			return age ? Seconds(*age) + " ago" : "never";
		}

		int Length(const std::string &text) {
			return static_cast<int>(Characters(text).size());
		}

		// The last minute of a field: a line for a number, a bar for yes and no.
		void DrawPast(Image &image, const Rect &area, const FieldLine &field, Color color) {
			const auto &past = field.past;
			const auto count = static_cast<int>(past.size());
			if (!count)
				return;
			const auto at = [&](int x) { return past[static_cast<std::size_t>(x * count / area.width)]; };
			if (field.kind == FieldLine::Kind::FLAG) {
				image.FillRect({area.x, area.y + area.height - 2, area.width, 2}, Dim(Dim(color)));
				for (int x = 0; x < area.width; ++x)
					if (at(x).value_or(0) > 0)
						image.FillRect({area.x + x, area.y, 1, area.height}, color);
				return;
			}
			std::optional<double> low, high;
			for (const auto &value : past)
				if (value) {
					low = std::min(low.value_or(*value), *value);
					high = std::max(high.value_or(*value), *value);
				}
			if (!low)
				return;
			// A tenth of the value is the least that fills the height, so that noise does not look like a change.
			const double size = std::max({*high - *low, 0.1 * std::max(std::abs(*low), std::abs(*high)), 1e-9});
			const double bottom = (*low + *high - size) / 2;
			std::optional<int> before;
			for (int x = 0; x < area.width; ++x) {
				const auto value = at(x);
				if (!value && !before)
					continue;
				const int y = value ? area.y + static_cast<int>(std::lround((1 - (*value - bottom) / size) * (area.height - 2)))
				                    : *before; // it is still the same until it is written again
				const int top = std::min(y, before.value_or(y)), end = std::max(y, before.value_or(y)) + 2;
				image.FillRect({area.x + x, top, 1, end - top}, color);
				before = y;
			}
		}
	} // namespace

	struct AwarenessPage::Row {
		std::vector<std::string> cells;
		Color color = kWhite;
		enum class Mark { NONE, GOOD, WRONG } mark = Mark::NONE;
		std::string note;                 // on a line of its own below
		std::string heading;              // on a line of its own above
		const FieldLine *field = nullptr; // whose past goes into the last column
	};

	struct AwarenessPage::Table {
		struct Column {
			std::string title;
			int least, most; // characters
		};
		std::vector<Column> columns;
		std::size_t rest = 0; // the column that takes the room that is left
		std::vector<Row> rows;
	};

	std::string AwarenessPage::Query() const {
		return std::string(CommandOf(view_)) + " raw" + (words_.empty() ? "" : " " + words_);
	}

	bool AwarenessPage::Answer(const std::vector<std::string> &lines, const Result &result) {
		if (answered_ && lines == lines_ && result.ok == result_.ok && result.message == result_.message)
			return false;
		chosen_at_ = ChosenIndex(); // where it was, if it is gone now
		answered_ = true;
		lines_ = lines;
		result_ = result;
		Awareness content = ReadAwareness(lines);
		if (content.picture != content_.picture)
			picture_room_ = {}; // unpack it again
		content_ = std::move(content);
		return true;
	}

	std::vector<std::string> AwarenessPage::Names() const {
		std::vector<std::string> names;
		if (!content_.details.empty())
			return names;
		for (const SensorLine &s : content_.sensors)
			names.push_back(s.name);
		for (const ProcessorLine &p : content_.processors)
			names.push_back(p.name);
		for (const FieldLine &f : content_.fields)
			names.push_back(f.path);
		return names;
	}

	std::size_t AwarenessPage::ChosenIndex() const {
		const std::vector<std::string> names = Names();
		const auto found = std::find(names.begin(), names.end(), chosen_);
		if (found != names.end())
			return static_cast<std::size_t>(found - names.begin());
		return names.empty() ? chosen_at_ : std::min(chosen_at_, names.size() - 1);
	}

	void AwarenessPage::Move(int step) {
		const std::vector<std::string> names = Names();
		if (names.empty()) {
			part_ = std::max(0, part_ + step); // Draw knows the end
			return;
		}
		const int last = static_cast<int>(names.size()) - 1;
		chosen_at_ = static_cast<std::size_t>(std::clamp(static_cast<int>(ChosenIndex()) + step, 0, last));
		chosen_ = names[chosen_at_];
	}

	std::string AwarenessPage::Chosen() const {
		const std::vector<std::string> names = Names();
		return names.empty() ? "" : JoinWords({names[ChosenIndex()]});
	}

	AwarenessPage::Table AwarenessPage::List(const Settings &settings) const {
		Table table;
		const Color dim = Dim(settings.text);
		if (view_ == View::SENSORS) {
			table.columns = {{"name", 10, 24}, {"port", 6, 24}, {"view", 5, 12}, {"rate", 5, 6}, {"last", 9, 10}};
			table.rest = 1;
			for (const SensorLine &s : content_.sensors) {
				Row row;
				const bool wrong = s.state == SensorLine::State::FAILS, good = s.state == SensorLine::State::WORKS;
				row.cells = {s.name, s.port, s.views.empty() ? "-" : s.views,
				             s.rate ? Decimal(*s.rate, *s.rate < 10 ? 1 : 0) + "/s" : "-", Ago(s.age)};
				row.color = wrong ? settings.warning : good ? settings.text : dim;
				row.mark = wrong ? Row::Mark::WRONG : good ? Row::Mark::GOOD : Row::Mark::NONE;
				row.note = s.note;
				table.rows.push_back(std::move(row));
			}
		} else if (view_ == View::PROCESSORS) {
			table.columns = {{"reads", 5, 12}, {"processor", 10, 25}, {"writes", 6, 99}, {"last", 9, 11}, {"time", 6, 9}};
			table.rest = 2;
			bool waiting = false;
			for (const ProcessorLine &p : content_.processors) {
				Row row;
				row.cells = {p.reads, p.name, p.writes, p.age ? Ago(p.age) : p.note,
				             p.seconds ? Decimal(*p.seconds * 1000, 1) + " ms" : ""};
				row.color = p.active ? settings.text : dim;
				row.mark = p.active ? Row::Mark::GOOD : Row::Mark::NONE;
				if (!p.active && !waiting)
					row.heading = "these wait for what they read";
				waiting = !p.active;
				table.rows.push_back(std::move(row));
			}
		} else {
			table.columns = {{"field", 10, 32}, {"value", 9, 10}, {"age", 6, 7}, {"from", 6, 10}, {"last minute", 11, 99}};
			table.rest = 4;
			for (const FieldLine &f : content_.fields) {
				Row row;
				row.cells = {f.path, f.kind == FieldLine::Kind::UNKNOWN ? "-" : f.value, f.age ? Seconds(*f.age) : "", f.writer,
				             ""};
				row.color = f.old ? settings.warning : f.kind == FieldLine::Kind::UNKNOWN ? dim : settings.text;
				row.mark = f.old ? Row::Mark::WRONG : Row::Mark::NONE;
				row.field = &f;
				table.rows.push_back(std::move(row));
			}
		}
		return table;
	}

	void AwarenessPage::DrawTitle(Image &image, const Rect &area, const Settings &settings, int part, int parts) const {
		const Font &font = Font::Small();
		const int columns = area.width / font.Width();
		std::string title = CommandOf(view_);
		if (!words_.empty())
			title += " > " + CleanLine(words_);
		if (parts > 1)
			title += " " + std::to_string(part + 1) + "/" + std::to_string(parts);
		title = Shorten(title, columns);
		image.DrawText({area.x, area.y}, title, font, settings.color, settings.outline, 1);
		const std::string sum = !answered_ ? "..." : result_.ok ? result_.message : "";
		if (const int room = columns - Length(title) - kGap; Length(sum) <= room)
			image.DrawText({area.x + (columns - Length(sum)) * font.Width(), area.y}, sum, font, Dim(settings.color),
			               settings.outline, 1);
		image.FillRect({area.x, area.y + font.Height() + 3, area.width, 2}, Dim(settings.color));
	}

	void AwarenessPage::Draw(Image &image, const Rect &area, const Settings &settings) {
		const Font &font = Font::Small();
		const int top = font.Height() + 8, columns = area.width / font.Width();
		const Rect inside{area.x, area.y + top, area.width, area.height - top - font.Height()};
		const bool list = !Names().empty();
		if (answered_ && !result_.ok) {
			DrawTitle(image, area, settings, 0, 1);
			int y = inside.y;
			for (const std::string &line : Wrap(CleanLine(result_.message), columns)) {
				image.DrawText({area.x, y}, line, font, settings.warning, settings.outline, 1);
				y += font.Height();
			}
		} else if (list)
			DrawList(image, inside, settings);
		else
			DrawDetails(image, inside, settings);
		const std::string keys = std::string(list         ? "PgUp PgDn choose   Enter opens   "
		                                     : parts_ > 1 ? "PgUp PgDn more   "
		                                                  : "") +
		                         "Esc back   End face";
		image.DrawText({area.x, area.y + area.height - font.Height()}, Shorten(keys, columns), font, Dim(settings.color),
		               settings.outline, 1);
	}

	void AwarenessPage::DrawList(Image &image, const Rect &area, const Settings &settings) {
		const Font &font = Font::Small();
		const int line = font.Height(), all = area.width / font.Width();
		const Table table = List(settings);

		// The columns are as wide as their longest text, within limits; one gets what is left.
		const std::size_t count = table.columns.size();
		std::vector<int> width(count), start(count);
		int used = kIndent + kGap * static_cast<int>(count - 1);
		for (std::size_t c = 0; c < count; ++c) {
			width[c] = table.columns[c].least;
			for (const Row &row : table.rows)
				width[c] = std::max(width[c], Length(row.cells[c]));
			width[c] = std::min(width[c], table.columns[c].most);
			used += c == table.rest ? 0 : width[c];
		}
		width[table.rest] = std::max(table.columns[table.rest].least, all - used);
		for (std::size_t c = 0, x = kIndent; c < count; x += static_cast<std::size_t>(width[c] + kGap), ++c)
			start[c] = static_cast<int>(x);
		// Nothing for a column of which too little would be left.
		const auto room = [&](std::size_t c) {
			const int left = std::min(width[c], all - start[c]);
			return left < std::min(kLeast, width[c]) ? 0 : left;
		};

		// A line goes with its note and heading to the next part when it does not fit.
		const int rows = std::max(1, area.height / line - 1);
		std::vector<int> part(table.rows.size());
		int parts = 0, filled = 0;
		for (std::size_t i = 0; i < table.rows.size(); ++i) {
			const int lines = 1 + !table.rows[i].note.empty() + !table.rows[i].heading.empty();
			if (filled + lines > rows && filled > 0)
				++parts, filled = 0;
			filled += lines;
			part[i] = parts;
		}
		const std::size_t chosen = ChosenIndex();
		const int shown = part[chosen];
		DrawTitle(image, {area.x, area.y - line - 8, area.width, line}, settings, shown, parts + 1);

		const auto text = [&](int column, int y, const std::string &words, int most, Color color) {
			if (most > 0)
				image.DrawText({area.x + column * font.Width(), y}, Shorten(words, most), font, color, settings.outline, 1);
		};
		int y = area.y;
		for (std::size_t c = 0; c < count; ++c)
			text(start[c], y, table.columns[c].title, room(c), settings.color);
		y += line;
		for (std::size_t i = 0; i < table.rows.size(); ++i) {
			const Row &row = table.rows[i];
			if (part[i] != shown)
				continue;
			if (!row.heading.empty()) {
				text(kIndent, y, row.heading, all - kIndent, settings.color);
				y += line;
			}
			if (i == chosen)
				image.FillRect({area.x - 4, y, area.width + 8, line * (row.note.empty() ? 1 : 2)}, settings.chosen);
			const double middle = y + line / 2.0;
			if (row.mark == Row::Mark::GOOD)
				image.FillEllipse({area.x + 8.0, middle}, 5, 5, settings.color);
			else if (row.mark == Row::Mark::WRONG)
				image.FillPolygon({{area.x + 8.0, middle - 6}, {area.x + 15.0, middle + 6}, {area.x + 1.0, middle + 6}},
				                  settings.warning);
			for (std::size_t c = 0; c < count; ++c)
				text(start[c], y, row.cells[c], room(c), row.color);
			if (row.field && room(table.rest) >= kLeast)
				DrawPast(image, {area.x + start[table.rest] * font.Width(), y + 3, room(table.rest) * font.Width(), line - 6},
				         *row.field, row.field->old ? settings.warning : settings.color);
			y += line;
			if (!row.note.empty()) {
				text(kIndent + 2, y, row.note, all - kIndent - 2, row.color);
				y += line;
			}
		}
	}

	void AwarenessPage::DrawPicture(Image &image, const Rect &area, const Settings &settings) {
		if (const Size room{area.width, area.height}; room != picture_room_) {
			picture_room_ = room;
			picture_ = {};
			try {
				const ColorImage from = ReadColor(content_.picture, area.width, area.height);
				picture_ = Image(from.width, from.height);
				std::copy(from.pixels.begin(), from.pixels.end(), picture_.Row(0));
			} catch (const std::exception &) {
			}
		}
		if (picture_.Width() == 0)
			image.DrawText({area.x, area.y}, "the picture is damaged", Font::Small(), settings.warning, settings.outline, 1);
		image.Draw({area.x + (area.width - picture_.Width()) / 2, area.y}, picture_);
	}

	// Loudness on both sides of a middle line, from kQuiet dB to 0, so that also a quiet voice can be seen. Speech is a bar
	// below.
	void AwarenessPage::DrawWave(Image &image, const Rect &area, const Settings &settings) const {
		constexpr double kQuiet = -72;
		const Font &font = Font::Small();
		const Wave &wave = content_.wave;
		const int bar = 10, labels = area.y + area.height - font.Height();
		const int height = (area.height - font.Height() - bar - 6) / 2, middle = area.y + height;
		const auto at = [&](const std::vector<std::optional<double>> &values, int x) {
			return values[static_cast<std::size_t>(x) * values.size() / static_cast<std::size_t>(area.width)];
		};
		const Rect below{area.x, labels - bar - 2, area.width, bar};
		image.FillRect({below.x, below.y + bar - 2, below.width, 2}, Dim(Dim(settings.color)));
		for (int x = 0; x < area.width; ++x) {
			if (const auto level = at(wave.levels, x)) {
				const int size = static_cast<int>(std::clamp(1 - *level / kQuiet, 0.0, 1.0) * (height - 1));
				image.FillRect({area.x + x, middle - size, 1, 2 * size + 1}, settings.color);
			}
			if (!wave.speech.empty() && at(wave.speech, x).value_or(0) > 0)
				image.FillRect({below.x + x, below.y, 1, bar}, settings.color);
		}
		const auto label = [&](int x, const std::string &text) {
			image.DrawText({x, labels}, text, font, Dim(settings.text), settings.outline, 1);
		};
		label(area.x, "-" + Decimal(wave.seconds, 0) + " s");
		label(area.x + (area.width - 6 * font.Width()) / 2, "speech");
		label(area.x + area.width - 3 * font.Width(), "now");
	}

	void AwarenessPage::DrawDetails(Image &image, const Rect &page, const Settings &settings) {
		const Font &font = Font::Small();
		struct Line {
			std::string name, value;
			bool wrong = false;
			const FieldLine *number = nullptr;
		};
		// The newest view, and the details beside or below it.
		Rect area = page;
		int name_width = kNameWidth;
		if (!content_.picture.empty()) {
			const bool beside = page.width >= 60 * font.Width();
			const Rect room{page.x, page.y, beside ? page.width * 9 / 16 : page.width, beside ? page.height - 6 : page.height / 2};
			DrawPicture(image, room, settings);
			if (beside) {
				name_width = 9;
				area = {page.x + room.width + font.Width(), page.y, page.width - room.width - font.Width(), page.height};
			} else
				area = {page.x, page.y + picture_.Height() + 6, page.width, page.height - picture_.Height() - 6};
		} else if (!content_.wave.levels.empty()) {
			const int height = page.height / 2 - font.Height();
			DrawWave(image, {page.x, page.y, page.width, height}, settings);
			area = {page.x, page.y + height + 4, page.width, page.height - height - 4};
		}
		std::vector<Line> lines;
		std::string before;
		for (const Detail &detail : content_.details) {
			std::string name = detail.name == before ? "" : detail.name;
			before = detail.name;
			for (const std::string &part : Wrap(detail.value, area.width / font.Width() - name_width))
				lines.push_back({std::exchange(name, ""), part, detail.wrong, nullptr});
		}
		for (const FieldLine &number : content_.fields)
			lines.push_back({number.path, number.value, false, &number});
		const int rows = std::max(1, area.height / font.Height()), count = static_cast<int>(lines.size());
		const int parts = std::max(1, (count + rows - 1) / rows);
		parts_ = parts;
		part_ = std::min(part_, parts - 1);
		DrawTitle(image, {page.x, page.y - font.Height() - 8, page.width, font.Height()}, settings, part_, parts);
		int y = area.y;
		for (int i = part_ * rows; i < std::min(count, (part_ + 1) * rows); ++i, y += font.Height()) {
			const Line &line = lines[static_cast<std::size_t>(i)];
			image.DrawText({area.x, y}, line.name, font, Dim(settings.text), settings.outline, 1);
			image.DrawText({area.x + name_width * font.Width(), y}, line.value, font,
			               line.wrong ? settings.warning : settings.text, settings.outline, 1);
			if (const int left = (name_width + 14) * font.Width(); line.number && left < area.width)
				DrawPast(image, {area.x + left, y + 3, area.width - left, font.Height() - 6}, *line.number, settings.color);
		}
	}
} // namespace bb::display
