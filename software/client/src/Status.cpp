#include "bb/Status.h"

#include <initializer_list>

#include "Record.h"

namespace bb {
	namespace {
		template <class E> E FromName(const std::string &name, std::initializer_list<E> all) {
			for (const E value : all)
				if (name == Name(value))
					return value;
			return *all.begin();
		}
	} // namespace

	const char *Name(AgentState state) {
		switch (state) {
		case AgentState::BUSY:
			return "busy";
		case AgentState::PAUSED:
			return "paused";
		case AgentState::IDLE:
			break;
		}
		return "idle";
	}

	const char *Name(TaskState state) {
		switch (state) {
		case TaskState::RUNNING:
			return "running";
		case TaskState::PAUSED:
			return "paused";
		case TaskState::STOPPED:
			break;
		}
		return "stopped";
	}

	std::vector<std::string> WriteStatus(const Status &s) {
		std::vector<std::string> lines;
		lines.push_back(Row("agent").Add(s.version).Add(static_cast<int>(s.uptime)).Add(std::string(Name(s.state))).Add(s.fault));
		if (!s.message.empty())
			lines.push_back(Row("message").Add(s.message));
		for (const std::string &line : s.running)
			lines.push_back(Row("running").Add(line));
		if (!s.last_command.line.empty()) {
			const CommandStatus &c = s.last_command;
			lines.push_back(Row("command").Add(c.line).Add(c.source).Add(c.ok).Add(c.message));
		}
		const TaskStatus &t = s.task;
		lines.push_back(Row("task")
		                    .Add(std::string(Name(t.state)))
		                    .Add(t.set)
		                    .Add(t.selection)
		                    .Add(t.action)
		                    .Add(t.step)
		                    .Add(t.steps)
		                    .Add(t.waiting)
		                    .Add(t.succeeded)
		                    .Add(t.failed)
		                    .Add(t.last_result));
		for (const std::string &label : t.path)
			lines.push_back(Row("path").Add(label));
		for (const std::string &line : s.task_output)
			lines.push_back(Row("output").Add(line));
		for (const DeviceStatus &d : s.devices)
			lines.push_back(Row("device")
			                    .Add(d.depth)
			                    .Add(d.name)
			                    .Add(d.type)
			                    .Add(d.external)
			                    .Add(d.is_virtual)
			                    .Add(d.available)
			                    .Add(d.detail));
		if (s.activity.count)
			lines.push_back(Row("activity").Add(s.activity.count).Add(s.activity.line));
		lines.push_back(Row("metrics").Add(s.metrics.temperature).Add(s.metrics.memory).Add(s.metrics.battery));
		if (!s.face.empty())
			lines.push_back(Row("face").Add(s.face));
		if (s.looks)
			lines.push_back(Row("looks").Add(s.looks));
		if (s.warnings)
			lines.push_back(Row("warnings").Add(s.warnings));
		return lines;
	}

	Status ReadStatus(const std::vector<std::string> &lines) {
		Status s;
		for (const std::string &line : lines) {
			Fields f(line);
			if (f.Key() == "agent") {
				s.version = f.Text();
				s.uptime = f.Int();
				s.state = FromName(f.Text(), {AgentState::IDLE, AgentState::BUSY, AgentState::PAUSED});
				s.fault = f.Text();
			} else if (f.Key() == "message") {
				s.message = f.Text();
			} else if (f.Key() == "running") {
				s.running.push_back(f.Text());
			} else if (f.Key() == "command") {
				CommandStatus &c = s.last_command;
				c.line = f.Text();
				c.source = f.Text();
				c.ok = f.Bool(true);
				c.message = f.Text();
			} else if (f.Key() == "task") {
				TaskStatus &t = s.task;
				t.state = FromName(f.Text(), {TaskState::STOPPED, TaskState::RUNNING, TaskState::PAUSED});
				t.set = f.Text();
				t.selection = f.Text();
				t.action = f.Text();
				t.step = f.Int();
				t.steps = f.Int();
				t.waiting = f.Int();
				t.succeeded = f.Int();
				t.failed = f.Int();
				t.last_result = f.Text();
			} else if (f.Key() == "path") {
				s.task.path.push_back(f.Text());
			} else if (f.Key() == "output") {
				s.task_output.push_back(f.Text());
			} else if (f.Key() == "device") {
				DeviceStatus d;
				d.depth = f.Int();
				d.name = f.Text();
				d.type = f.Text();
				d.external = f.Bool();
				d.is_virtual = f.Bool();
				d.available = f.Bool(true);
				d.detail = f.Text();
				s.devices.push_back(std::move(d));
			} else if (f.Key() == "activity") {
				s.activity.count = f.Int();
				s.activity.line = f.Text();
			} else if (f.Key() == "metrics") {
				s.metrics.temperature = f.Optional();
				s.metrics.memory = f.Optional();
				s.metrics.battery = f.Optional();
			} else if (f.Key() == "face") {
				s.face = f.Text();
			} else if (f.Key() == "looks") {
				s.looks = f.Int();
			} else if (f.Key() == "warnings") {
				s.warnings = f.Int();
			}
		}
		return s;
	}
} // namespace bb
