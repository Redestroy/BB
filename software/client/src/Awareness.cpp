#include "bb/Awareness.h"

#include <exception>

#include "Record.h"
#include "bb/Picture.h"

namespace bb {
	namespace {
		std::string Values(const char *key, const std::vector<std::optional<double>> &values) {
			Row row(key);
			for (const auto &value : values)
				row.Add(value);
			return row;
		}
		std::vector<std::optional<double>> ReadValues(Fields &f) {
			std::vector<std::optional<double>> values;
			while (f.More())
				values.push_back(f.Number());
			return values;
		}
		SensorLine::State ReadState(Fields &f) {
			const std::string state = f.Text();
			for (const auto known : {SensorLine::State::WORKS, SensorLine::State::FAILS})
				if (state == Name(known))
					return known;
			return SensorLine::State::WAITS;
		}
	} // namespace

	const char *Name(SensorLine::State state) {
		return state == SensorLine::State::WORKS ? "works" : state == SensorLine::State::FAILS ? "fails" : "waits";
	}

	const char *Name(FieldLine::Kind kind) {
		switch (kind) {
		case FieldLine::Kind::NUMBER:
			return "number";
		case FieldLine::Kind::FLAG:
			return "flag";
		case FieldLine::Kind::TEXT:
			return "text";
		case FieldLine::Kind::UNKNOWN:
			break;
		}
		return "unknown";
	}

	std::vector<std::string> WriteAwareness(const Awareness &a) {
		std::vector<std::string> lines;
		for (const SensorLine &s : a.sensors)
			lines.push_back(Row("sensor")
			                    .Add(s.name)
			                    .Add(std::string(Name(s.state)))
			                    .Add(s.port)
			                    .Add(s.views)
			                    .Add(s.rate)
			                    .Add(s.age)
			                    .Add(s.note));
		for (const ProcessorLine &p : a.processors)
			lines.push_back(
			    Row("processor").Add(p.name).Add(p.active).Add(p.reads).Add(p.writes).Add(p.age).Add(p.seconds).Add(p.note));
		for (const FieldLine &f : a.fields) {
			lines.push_back(
			    Row("field").Add(f.path).Add(std::string(Name(f.kind))).Add(f.value).Add(f.age).Add(f.old).Add(f.writer));
			if (!f.past.empty())
				lines.push_back(Values("past", f.past)); // of the field in the line above
		}
		for (const ActuatorLine &d : a.actuators) {
			lines.push_back(
			    Row("actuator").Add(d.name).Add(std::string(Name(d.state))).Add(d.port).Add(d.controller).Add(d.note));
			for (const ActionLine &action : d.actions) // of the actuator in the line above
				lines.push_back(Row("action").Add(action.name).Add(action.range));
		}
		for (const StorageLine &d : a.storage)
			lines.push_back(Row("storage")
			                    .Add(d.name)
			                    .Add(std::string(Name(d.state)))
			                    .Add(d.port)
			                    .Add(d.holds)
			                    .Add(d.size)
			                    .Add(d.left)
			                    .Add(d.used)
			                    .Add(d.low)
			                    .Add(d.note));
		for (const LinkLine &d : a.links) {
			lines.push_back(Row("link")
			                    .Add(d.name)
			                    .Add(std::string(Name(d.state)))
			                    .Add(d.port)
			                    .Add(d.link)
			                    .Add(d.received)
			                    .Add(d.sent)
			                    .Add(d.note));
			if (!d.traffic.past.empty())
				lines.push_back(Values("traffic", d.traffic.past));
		}
		for (const Detail &d : a.details)
			lines.push_back(Row("detail").Add(d.name).Add(d.value).Add(d.wrong));
		for (const Limit &l : a.limits)
			lines.push_back(Row("limit").Add(l.value).Add(l.text));
		if (!a.wave.levels.empty()) {
			lines.push_back(Row("wave").Add(a.wave.seconds));
			lines.push_back(Values("levels", a.wave.levels));
			lines.push_back(Values("speech", a.wave.speech));
		}
		if (!a.picture.empty()) {
			const std::vector<std::string> picture = WriteShown({"", a.picture});
			for (auto part = picture.begin() + 1; part != picture.end(); ++part)
				lines.push_back(Row("picture").Add(*part));
		}
		return lines;
	}

	Awareness ReadAwareness(const std::vector<std::string> &lines) {
		Awareness a;
		std::vector<std::string> picture{""};
		for (const std::string &line : lines) {
			Fields f(line);
			if (f.Key() == "sensor") {
				SensorLine s;
				s.name = f.Text();
				s.state = ReadState(f);
				s.port = f.Text();
				s.views = f.Text();
				s.rate = f.Number();
				s.age = f.Number();
				s.note = f.Text();
				a.sensors.push_back(std::move(s));
			} else if (f.Key() == "processor") {
				ProcessorLine p;
				p.name = f.Text();
				p.active = f.Bool();
				p.reads = f.Text();
				p.writes = f.Text();
				p.age = f.Number();
				p.seconds = f.Number();
				p.note = f.Text();
				a.processors.push_back(std::move(p));
			} else if (f.Key() == "field") {
				FieldLine field;
				field.path = f.Text();
				const std::string kind = f.Text();
				for (const auto known : {FieldLine::Kind::NUMBER, FieldLine::Kind::FLAG, FieldLine::Kind::TEXT})
					if (kind == Name(known))
						field.kind = known;
				field.value = f.Text();
				field.age = f.Number();
				field.old = f.Bool();
				field.writer = f.Text();
				a.fields.push_back(std::move(field));
			} else if (f.Key() == "past" && !a.fields.empty()) {
				a.fields.back().past = ReadValues(f);
			} else if (f.Key() == "actuator") {
				ActuatorLine d;
				d.name = f.Text();
				d.state = ReadState(f);
				d.port = f.Text();
				d.controller = f.Text();
				d.note = f.Text();
				a.actuators.push_back(std::move(d));
			} else if (f.Key() == "action" && !a.actuators.empty()) {
				ActionLine action;
				action.name = f.Text();
				action.range = f.Text();
				a.actuators.back().actions.push_back(std::move(action));
			} else if (f.Key() == "storage") {
				StorageLine d;
				d.name = f.Text();
				d.state = ReadState(f);
				d.port = f.Text();
				d.holds = f.Text();
				d.size = f.Text();
				d.left = f.Text();
				d.used = f.Number();
				d.low = f.Bool();
				d.note = f.Text();
				a.storage.push_back(std::move(d));
			} else if (f.Key() == "link") {
				LinkLine d;
				d.name = f.Text();
				d.state = ReadState(f);
				d.port = f.Text();
				d.link = f.Text();
				d.received = f.Text();
				d.sent = f.Text();
				d.note = f.Text();
				d.traffic.kind = FieldLine::Kind::NUMBER;
				a.links.push_back(std::move(d));
			} else if (f.Key() == "traffic" && !a.links.empty()) {
				a.links.back().traffic.past = ReadValues(f);
			} else if (f.Key() == "limit") {
				const double value = f.Number().value_or(0);
				a.limits.push_back({value, f.Text()});
			} else if (f.Key() == "wave") {
				a.wave.seconds = f.Number().value_or(0);
			} else if (f.Key() == "levels") {
				a.wave.levels = ReadValues(f);
			} else if (f.Key() == "speech") {
				a.wave.speech = ReadValues(f);
			} else if (f.Key() == "picture") {
				picture.push_back(f.Text());
			} else if (f.Key() == "detail") {
				Detail d;
				d.name = f.Text();
				d.value = f.Text();
				d.wrong = f.Bool();
				a.details.push_back(std::move(d));
			}
		}
		try {
			a.picture = ReadShown(picture).jpeg;
		} catch (const std::exception &) { // a damaged one is none
		}
		return a;
	}
} // namespace bb
