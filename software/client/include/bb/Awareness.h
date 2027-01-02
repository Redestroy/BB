#pragma once
// What BB is aware of, for a display: the answers to `sensors raw [NAME]`, `processors raw [NAME]` and `world raw [FIELD]`,
// and of what it can use: `actuators raw [NAME]`, `storage raw [NAME]` and `communication raw [NAME]`.
// Data and no layout. The last line of the answer (Result::message) sums it up.
#include <optional>
#include <string>
#include <vector>

namespace bb {
	struct SensorLine {
		enum class State { WORKS, FAILS, WAITS } state = State::WAITS;
		std::string name;
		std::string port;
		std::string views;          // their codes
		std::optional<double> rate; // views a second
		std::optional<double> age;  // s since the last view
		std::string note;           // why it does not work or gives nothing
	};

	struct ProcessorLine {
		std::string name;
		bool active = false;           // the others wait for what they read
		std::string reads;             // codes of views, else fields
		std::string writes;            // fields, and groups of them
		std::optional<double> age;     // s since the last view
		std::optional<double> seconds; // for one view, on average
		std::string note;              // such as that no view came yet
	};

	struct FieldLine {
		enum class Kind { UNKNOWN, NUMBER, FLAG, TEXT } kind = Kind::UNKNOWN;
		std::string path;
		std::string value; // for people to read, with its unit
		std::optional<double> age;
		bool old = false; // tasks do not use it any more
		std::string writer;
		// The last minute in equal parts, the oldest first. A part without a value is empty; a flag is 0 or 1.
		std::vector<std::optional<double>> past;
	};

	struct ActionLine {
		std::string name;  // an MRS action, or a command of BB
		std::string range; // what it can take
	};

	struct ActuatorLine {
		SensorLine::State state = SensorLine::State::WAITS;
		std::string name;
		std::string port;
		std::string controller; // what gives it its orders
		std::string note;       // what it does now, or why it does not work
		std::vector<ActionLine> actions;
	};

	struct StorageLine {
		SensorLine::State state = SensorLine::State::WAITS;
		std::string name;
		std::string port;
		std::string holds;          // such as "disk" or "energy"
		std::string size, left;     // for people to read, with their unit
		std::optional<double> used; // the part, from 0 to 1
		bool low = false;           // little is left
		std::string note;
	};

	struct LinkLine {
		SensorLine::State state = SensorLine::State::WAITS;
		std::string name;
		std::string port;
		std::string link;           // its speed, "up", "down" or nothing
		std::string received, sent; // in the last second
		std::string note;
		FieldLine traffic; // only its past: both directions, in bytes a second
	};

	// The last seconds of a microphone in equal parts, the oldest first. Empty where there was no sound.
	struct Wave {
		double seconds = 0;
		std::vector<std::optional<double>> levels; // the loudest sample of each part in dB, where 0 is the loudest possible
		std::vector<std::optional<double>> speech; // 1 where BB took it for speech
	};

	// A value at which BB warns.
	struct Limit {
		double value = 0;
		std::string text; // such as "dark: < 10"
	};

	// One thing about the sensor, processor or field that was asked for.
	struct Detail {
		std::string name, value;
		bool wrong = false; // it tells about a fault
	};

	struct Awareness {
		std::vector<SensorLine> sensors;
		std::vector<ProcessorLine> processors;
		std::vector<FieldLine> fields;
		std::vector<ActuatorLine> actuators;
		std::vector<StorageLine> storage;
		std::vector<LinkLine> links;
		std::vector<Detail> details; // when one was asked for, in place of a list
		// Of one sensor, its newest view: a JPEG file, the last sound, or its numbers, which are in `fields`.
		std::string picture;
		Wave wave;
		std::vector<Limit> limits; // of one field, which is in `fields` with its past
	};

	const char *Name(SensorLine::State state);
	const char *Name(FieldLine::Kind kind);

	// As lines, and back. As with Status, new fields go at the end of a line, and what is not known is ignored.
	std::vector<std::string> WriteAwareness(const Awareness &awareness);
	Awareness ReadAwareness(const std::vector<std::string> &lines);
} // namespace bb
