#include "bb/Awareness.h"

#include "Record.h"

namespace bb {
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
			if (!f.past.empty()) { // of the field in the line above
				Row past("past");
				for (const auto &value : f.past)
					past.Add(value);
				lines.push_back(past);
			}
		}
		for (const Detail &d : a.details)
			lines.push_back(Row("detail").Add(d.name).Add(d.value).Add(d.wrong));
		return lines;
	}

	Awareness ReadAwareness(const std::vector<std::string> &lines) {
		Awareness a;
		for (const std::string &line : lines) {
			Fields f(line);
			if (f.Key() == "sensor") {
				SensorLine s;
				s.name = f.Text();
				const std::string state = f.Text();
				for (const auto known : {SensorLine::State::WORKS, SensorLine::State::FAILS})
					if (state == Name(known))
						s.state = known;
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
				while (f.More())
					a.fields.back().past.push_back(f.Number());
			} else if (f.Key() == "detail") {
				Detail d;
				d.name = f.Text();
				d.value = f.Text();
				d.wrong = f.Bool();
				a.details.push_back(std::move(d));
			}
		}
		return a;
	}
} // namespace bb
