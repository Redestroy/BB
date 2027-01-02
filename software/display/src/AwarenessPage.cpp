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
			switch (view) {
			case View::SENSORS:
				return "sensors";
			case View::PROCESSORS:
				return "processors";
			case View::WORLD:
				return "world";
			case View::ACTUATORS:
				return "actuators";
			case View::STORAGE:
				return "storage";
			case View::COMMUNICATION:
				return "communication";
			default:
				return "";
			}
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

		// A line through the values from the left to the right. `row` gives the height of a value.
		template <class Row>
		void DrawLine(Image &image, const Rect &area, const std::vector<std::optional<double>> &values, const Row &row,
		              Color color) {
			std::optional<int> before;
			for (int x = 0; x < area.width; ++x) {
				const auto value = values[static_cast<std::size_t>(x) * values.size() / static_cast<std::size_t>(area.width)];
				if (!value && !before)
					continue;
				const int y = value ? row(*value) : *before; // it is still the same until it is written again
				const int top = std::min(y, before.value_or(y)), end = std::max(y, before.value_or(y)) + 2;
				image.FillRect({area.x + x, top, 1, end - top}, color);
				before = y;
			}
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
			DrawLine(
			    image, area, past,
			    [&](double value) {
				    return area.y + static_cast<int>(std::lround((1 - (value - bottom) / size) * (area.height - 2)));
			    },
			    color);
		}
	} // namespace

	struct AwarenessPage::Row {
		std::vector<std::string> cells;
		Color color = kWhite;
		enum class Mark { NONE, GOOD, WRONG } mark = Mark::NONE;
		std::string note;                           // on a line of its own below
		std::string heading;                        // on a line of its own above
		std::vector<std::vector<std::string>> more; // cells of further lines, which belong to this one
		const FieldLine *field = nullptr;           // whose past goes into the last column
		std::optional<double> filled;               // from 0 to 1, as a bar in the last column

		int Lines() const { return 1 + static_cast<int>(more.size()) + !note.empty(); } // that can be chosen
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

	bool AwarenessPage::Has(View view) {
		return *CommandOf(view) != 0;
	}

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
		for (const ActuatorLine &a : content_.actuators)
			names.push_back(a.name);
		for (const StorageLine &s : content_.storage)
			names.push_back(s.name);
		for (const LinkLine &l : content_.links)
			names.push_back(l.name);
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
		// The line of a device, without its cells.
		const auto part = [&](SensorLine::State state, const std::string &note) {
			Row row;
			const bool wrong = state == SensorLine::State::FAILS, good = state == SensorLine::State::WORKS;
			row.color = wrong ? settings.warning : good ? settings.text : dim;
			row.mark = wrong ? Row::Mark::WRONG : good ? Row::Mark::GOOD : Row::Mark::NONE;
			row.note = note;
			return row;
		};
		if (view_ == View::SENSORS) {
			table.columns = {{"name", 10, 24}, {"port", 6, 24}, {"view", 5, 12}, {"rate", 5, 6}, {"last", 9, 10}};
			table.rest = 1;
			for (const SensorLine &s : content_.sensors) {
				Row row = part(s.state, s.note);
				row.cells = {s.name, s.port, s.views.empty() ? "-" : s.views,
				             s.rate ? Decimal(*s.rate, *s.rate < 10 ? 1 : 0) + "/s" : "-", Ago(s.age)};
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
		} else if (view_ == View::ACTUATORS) {
			table.columns = {{"name", 8, 16}, {"action", 6, 20}, {"range", 10, 99}, {"controller", 10, 16}};
			table.rest = 2;
			for (const ActuatorLine &a : content_.actuators) {
				Row row = part(a.state, a.note);
				row.cells = {a.name, "-", "", a.controller};
				for (std::size_t i = 0; i < a.actions.size(); ++i)
					if (i == 0)
						row.cells[1] = a.actions[i].name, row.cells[2] = a.actions[i].range;
					else
						row.more.push_back({"", a.actions[i].name, a.actions[i].range, ""});
				table.rows.push_back(std::move(row));
			}
		} else if (view_ == View::STORAGE) {
			table.columns = {{"name", 8, 20}, {"holds", 6, 10}, {"size", 8, 10}, {"left", 8, 10}, {"used", 10, 99}};
			table.rest = 4;
			for (const StorageLine &s : content_.storage) {
				const auto or_none = [](const std::string &text) { return text.empty() ? "-" : text; };
				Row row = part(s.state, s.note);
				row.cells = {s.name, or_none(s.holds), or_none(s.size), or_none(s.left),
				             s.used ? Decimal(100 * *s.used, 0) + " %" : "-"};
				row.filled = s.used;
				if (s.low) {
					row.color = settings.warning;
					row.mark = Row::Mark::WRONG;
				}
				table.rows.push_back(std::move(row));
			}
		} else if (view_ == View::COMMUNICATION) {
			table.columns = {{"name", 8, 12},     {"port", 6, 14},  {"link", 5, 12},
			                 {"receives", 9, 11}, {"sends", 9, 11}, {"last minute", 11, 99}};
			table.rest = 5;
			for (const LinkLine &l : content_.links) {
				Row row = part(l.state, l.note);
				row.cells = {l.name, l.port, l.link.empty() ? "-" : l.link, l.received, l.sent, ""};
				row.field = &l.traffic;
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
			for (const Row &row : table.rows) {
				width[c] = std::max(width[c], Length(row.cells[c]));
				for (const auto &cells : row.more)
					width[c] = std::max(width[c], Length(cells[c]));
			}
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
			const int lines = table.rows[i].Lines() + !table.rows[i].heading.empty();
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
				image.FillRect({area.x - 4, y, area.width + 8, line * row.Lines()}, settings.chosen);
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
			if (const int from = start[table.rest] + 6, left = all - from; row.filled && left >= kLeast) { // after "100 %"
				const Rect bar{area.x + from * font.Width(), y + 4, left * font.Width(), line - 8};
				image.FillRect(bar, Dim(Dim(Dim(settings.color))));
				image.FillRect({bar.x, bar.y, static_cast<int>(std::lround(*row.filled * bar.width)), bar.height},
				               row.mark == Row::Mark::WRONG ? settings.warning : settings.color);
			}
			y += line;
			for (const auto &cells : row.more) {
				for (std::size_t c = 0; c < count; ++c)
					text(start[c], y, cells[c], room(c), row.color);
				y += line;
			}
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

	// The last minute of one field: a line with a scale and the limits of warnings, or a bar for yes and no.
	void AwarenessPage::DrawGraph(Image &image, const Rect &area, const Settings &settings) const {
		const Font &font = Font::Small();
		const FieldLine &field = content_.fields[0];
		const Color color = field.old ? settings.warning : settings.color, grid = Dim(Dim(Dim(settings.color)));
		const auto label = [&](int x, int y, const std::string &text, Color in) {
			image.DrawText({x, y}, text, font, in, settings.outline, 1);
		};
		Rect plot{area.x, area.y, area.width, area.height - font.Height() - 2};
		const auto times = [&] {
			label(plot.x, area.y + area.height - font.Height(), "-60 s", Dim(settings.text));
			label(plot.x + plot.width - 3 * font.Width(), area.y + area.height - font.Height(), "now", Dim(settings.text));
		};
		if (field.kind == FieldLine::Kind::FLAG) {
			DrawPast(image, plot, field, color);
			times();
			return;
		}
		std::optional<double> low, high;
		const auto include = [&](double value) {
			low = std::min(low.value_or(value), value);
			high = std::max(high.value_or(value), value);
		};
		for (const auto &value : field.past)
			if (value)
				include(*value);
		for (const Limit &limit : content_.limits)
			include(limit.value);
		if (!low)
			return;
		// From one round number to another, with steps of 1, 2 or 5 and no more lines than have room.
		const double size = std::max({*high - *low, 0.1 * std::max(std::abs(*low), std::abs(*high)), 1e-6});
		const int most = std::max(1, plot.height / (2 * font.Height()));
		double step = std::pow(10, std::floor(std::log10(size / most)));
		for (const double factor : {2.0, 2.5, 2.0}) { // 1, 2, 5, 10
			if (std::floor(*low / step) + most >= std::ceil(*high / step))
				break;
			step *= factor;
		}
		const double bottom = std::floor(*low / step) * step;
		const double top = std::max(std::ceil(*high / step), std::floor(*low / step) + 1) * step;
		const int digits = std::clamp(static_cast<int>(-std::floor(std::log10(step) + 1e-9)), 0, 6);
		const int width = std::max(Length(Decimal(bottom, digits)), Length(Decimal(top, digits))) + 1;
		plot.x += width * font.Width();
		plot.width -= width * font.Width();
		plot.y += font.Height() / 2; // for half of the highest number
		plot.height -= font.Height() / 2;
		if (plot.width < 1)
			return;
		const auto at = [&](double value) {
			return plot.y + static_cast<int>(std::lround((top - value) / (top - bottom) * (plot.height - 2)));
		};
		const int lines = static_cast<int>(std::lround((top - bottom) / step));
		for (int i = 0; i <= lines; ++i) {
			const double value = bottom + i * step;
			image.FillRect({plot.x, at(value), plot.width, 1}, grid);
			const std::string text = Decimal(std::abs(value) < step / 2 ? 0 : value, digits);
			label(plot.x - (Length(text) + 1) * font.Width(), at(value) - font.Height() / 2, text, Dim(settings.text));
		}
		DrawLine(image, plot, field.past, at, color);
		for (const Limit &limit : content_.limits) {
			const int y = at(limit.value);
			for (int x = 0; x < plot.width; x += 12)
				image.FillRect({plot.x + x, y, std::min(6, plot.width - x), 2}, settings.warning);
			label(plot.x + 8, y - font.Height() >= plot.y ? y - font.Height() : y + 3, "warn " + limit.text, settings.warning);
		}
		times();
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
			const Rect room{page.x, page.y, beside ? page.width * 9 / 16 : page.width,
			                beside ? page.height - 6 : page.height / 2};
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
		const bool graph = view_ == View::WORLD && content_.fields.size() == 1;
		std::vector<Line> lines;
		std::string before;
		for (const Detail &detail : content_.details) {
			std::string name = detail.name == before ? "" : detail.name;
			before = detail.name;
			for (const std::string &part : Wrap(detail.value, area.width / font.Width() - name_width))
				lines.push_back({std::exchange(name, ""), part, detail.wrong, nullptr});
		}
		if (graph) { // in the room that the details leave, but not too little
			const bool flag = content_.fields[0].kind == FieldLine::Kind::FLAG;
			const int room = page.height - static_cast<int>(lines.size()) * font.Height() - 6;
			const int height = flag ? 3 * font.Height() : std::max(room, page.height * 2 / 5);
			DrawGraph(image, {page.x, page.y, page.width, height}, settings);
			area = {page.x, page.y + height + 6, page.width, page.height - height - 6};
		} else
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
