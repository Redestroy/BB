// Text and the status record.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include "bb/Awareness.h"
#include "bb/Status.h"
#include "bb/Text.h"

using Words = std::vector<std::string>;

TEST_CASE("command lines split into words") {
	CHECK(bb::SplitWords("  show  hello\tthere ") == Words{"show", "hello", "there"});
	CHECK(bb::SplitWords(R"(a "b c" 'd "e' f\ g "\"" '')") == Words{"a", "b c", "d \"e", "f g", "\"", ""});
	CHECK(bb::SplitWords("").empty());
	CHECK_THROWS_AS(bb::SplitWords("say \"hi"), std::invalid_argument);
	CHECK_THROWS_AS(bb::SplitWords("say \\"), std::invalid_argument);
}

TEST_CASE("joined words split back into the same words") {
	const Words words{"show", "two words", "", "it's", "a\"b", "back\\slash", "#T:"};
	CHECK(bb::SplitWords(bb::JoinWords(words)) == words);
	CHECK(bb::JoinWords({"task", "load", "a.mrst"}) == "task load a.mrst");
}

TEST_CASE("output lines cannot carry terminal control codes") {
	CHECK(bb::CleanLine("a\x1b[2Jb\x7f\tc") == "a [2Jb \tc");
	CHECK(bb::CleanLines("one\r\ntwo\n\nthree\n") == Words{"one", "two", "", "three"});
	CHECK(bb::CleanLines("") == Words{""});
}

TEST_CASE("the status record survives writing and reading") {
	bb::Status s;
	s.version = "1.2.3";
	s.uptime = 12.7;
	s.state = bb::AgentState::PAUSED;
	s.fault = "a\\b\tc";
	s.message = "line one\nline two";
	s.running = {"play x.wav", "exec y"};
	s.last_command = {"show hi", "keyboard", false, "no display"};
	s.task.state = bb::TaskState::PAUSED;
	s.task.set = "demo.mrst";
	s.task.selection = "file order";
	s.task.path = {"op.1", "op.1.2"};
	s.task.action = "A_W 2";
	s.task.step = 2, s.task.steps = 3, s.task.waiting = 4, s.task.succeeded = 5, s.task.failed = 6;
	s.task.last_result = "op.0 SUCCEEDED";
	s.task_output = {"a\tb", "c"};
	s.devices = {{0, "bb", "head", false, false, true, ""}, {1, "cam", "camera", true, true, false, "USB 1-2"}};

	s.activity = {7, "tree"};
	s.metrics.temperature = -3;
	s.metrics.memory = 0;
	s.face = "whistle";

	const bb::Status r = bb::ReadStatus(bb::WriteStatus(s));
	CHECK(bb::WriteStatus(r) == bb::WriteStatus(s));
	CHECK(r.version == s.version);
	CHECK(r.uptime == 12.0);
	CHECK(r.state == s.state);
	CHECK(r.fault == s.fault);
	CHECK(r.message == s.message);
	CHECK(r.running == s.running);
	CHECK(r.last_command.line == "show hi");
	CHECK(r.last_command.source == "keyboard");
	CHECK_FALSE(r.last_command.ok);
	CHECK(r.last_command.message == "no display");
	CHECK(r.task.state == s.task.state);
	CHECK(r.task.path == s.task.path);
	CHECK(r.task.failed == 6);
	CHECK(r.task.last_result == s.task.last_result);
	CHECK(r.task_output == s.task_output);
	CHECK(r.activity.count == 7);
	CHECK(r.activity.line == "tree");
	CHECK(r.metrics.temperature == -3);
	CHECK(r.metrics.memory == 0);
	CHECK_FALSE(r.metrics.battery.has_value());
	CHECK(r.face == "whistle");
	REQUIRE(r.devices.size() == 2);
	CHECK(r.devices[1].name == "cam");
	CHECK(r.devices[1].external);
	CHECK(r.devices[1].is_virtual);
	CHECK_FALSE(r.devices[1].available);
	CHECK(r.devices[1].detail == "USB 1-2");
}

TEST_CASE("a status from another version still reads") {
	const bb::Status s = bb::ReadStatus({"agent\t9.0\t5\tdancing\t\tnew field", "hologram\tx", "device\t1\tcam", "", "task"});
	CHECK(s.version == "9.0");
	CHECK(s.state == bb::AgentState::IDLE);
	REQUIRE(s.devices.size() == 1);
	CHECK(s.devices[0].available);
}

TEST_CASE("what BB is aware of goes over the socket unchanged") {
	bb::Awareness a;
	a.sensors = {{bb::SensorLine::State::FAILS, "eye", "USB\t1-2", "V_IMG", 4.5, {}, "late"}};
	a.processors = {{"Scene", true, "V_IMG", "camera", 0.1, 0.0048, ""}};
	bb::FieldLine field;
	field.kind = bb::FieldLine::Kind::FLAG;
	field.path = "camera.motion";
	field.value = "yes";
	field.old = true;
	field.past = {{}, 0, 1, {}};
	a.fields = {field};
	a.details = {{"state", "fails", true}};
	a.picture = std::string(5000, '\xFE');
	bb::ActuatorLine arm;
	arm.name = "arm";
	arm.controller = "fcu";
	arm.actions = {{"A_MOT", "-1 to 1"}, {"wave", ""}};
	a.actuators = {arm};
	bb::StorageLine disk;
	disk.state = bb::SensorLine::State::WORKS;
	disk.name = "disk";
	disk.used = 0.5;
	disk.low = true;
	a.storage = {disk};
	bb::LinkLine link;
	link.name = "network";
	link.link = "up";
	link.traffic.past = {1, {}, 3};
	a.links = {link};
	a.limits = {{-60.5, "quiet: < -60.5"}};
	a.wave = {10, {-3.5, {}}, {0, 1}};
	const std::vector<std::string> lines = bb::WriteAwareness(a);
	CHECK(bb::WriteAwareness(bb::ReadAwareness(lines)) == lines);
	const bb::Awareness back = bb::ReadAwareness(lines);
	CHECK(back.sensors.at(0).port == "USB\t1-2");
	CHECK(back.sensors[0].state == bb::SensorLine::State::FAILS);
	CHECK_FALSE(back.sensors[0].age.has_value());
	CHECK(back.processors.at(0).seconds == doctest::Approx(0.0048));
	CHECK(back.fields.at(0).past == field.past);
	CHECK(back.details.at(0).wrong);
	CHECK(back.picture == a.picture);
	CHECK(back.actuators.at(0).actions.at(1).name == "wave");
	CHECK(back.storage.at(0).used == 0.5);
	CHECK(back.storage[0].low);
	CHECK(back.links.at(0).traffic.past == link.traffic.past);
	CHECK(back.limits.at(0).value == -60.5);
	CHECK(back.limits[0].text == "quiet: < -60.5");
	CHECK(back.wave.levels == a.wave.levels);
	CHECK(back.wave.speech == a.wave.speech);
	CHECK(bb::ReadAwareness({"picture\t???"}).picture.empty());
	CHECK(bb::ReadAwareness({"", "past\t1", "news\tx", "sensor"}).sensors.size() == 1);
}
