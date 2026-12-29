#include "Json.h"

#include <cstdio>

namespace bb {
	namespace {
		// The length of the UTF-8 character at `at`, or 0 when there is none.
		std::size_t CharacterSize(const std::string &text, std::size_t at) {
			const auto byte = [&](std::size_t i) -> unsigned {
				return i < text.size() ? static_cast<unsigned char>(text[i]) : 0u;
			};
			const unsigned first = byte(at);
			if (first < 0x80)
				return 1;
			const std::size_t size = first >= 0xC2 && first < 0xE0   ? 2
			                         : (first & 0xF0) == 0xE0        ? 3
			                         : first >= 0xF0 && first < 0xF5 ? 4
			                                                         : 0;
			for (std::size_t i = 1; i < size; ++i)
				if ((byte(at + i) & 0xC0) != 0x80)
					return 0;
			const unsigned second = byte(at + 1);
			// Too long for the character, half of a pair, or above the last character.
			if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second >= 0xA0) || (first == 0xF0 && second < 0x90) ||
			    (first == 0xF4 && second >= 0x90))
				return 0;
			return size;
		}

		class Object {
		  public:
			Object &Raw(const char *name, const std::string &value) {
				text_ += (text_.empty() ? "" : ",") + JsonText(name) + ":" + value;
				return *this;
			}
			Object &Add(const char *name, const std::string &value) { return Raw(name, JsonText(value)); }
			Object &Add(const char *name, const char *value) { return Raw(name, JsonText(value)); }
			Object &Add(const char *name, bool value) { return Raw(name, value ? "true" : "false"); }
			Object &Add(const char *name, int value) { return Raw(name, std::to_string(value)); }
			Object &Add(const char *name, const std::optional<int> &value) {
				return Raw(name, value ? std::to_string(*value) : "null");
			}
			Object &Add(const char *name, const std::vector<std::string> &value) { return Raw(name, JsonList(value)); }
			std::string Text() const { return "{" + text_ + "}"; }

		  private:
			std::string text_;
		};
	} // namespace

	std::string JsonText(const std::string &text) {
		std::string json = "\"";
		for (std::size_t at = 0; at < text.size();) {
			const std::size_t size = CharacterSize(text, at);
			const auto c = static_cast<unsigned char>(text[at]);
			if (size == 0)
				json += "\xEF\xBF\xBD";
			else if (size > 1)
				json.append(text, at, size);
			else if (c < 0x20 || c == 0x7f) {
				char escaped[8];
				std::snprintf(escaped, sizeof escaped, "\\u%04x", static_cast<unsigned>(c));
				json += escaped;
			} else {
				if (c == '"' || c == '\\')
					json += '\\';
				json += text[at];
			}
			at += size ? size : 1;
		}
		return json + '"';
	}

	std::string JsonList(const std::vector<std::string> &texts) {
		std::string json;
		for (const std::string &text : texts)
			json += (json.empty() ? "" : ",") + JsonText(text);
		return "[" + json + "]";
	}

	std::string JsonResult(const Result &result, const std::vector<std::string> &output) {
		return Object().Add("ok", result.ok).Add("message", result.message).Add("output", output).Text() + "\n";
	}

	std::string JsonAsset(const Asset &a) {
		return Object().Add("path", a.path).Raw("size", std::to_string(a.size)).Add("sha256", a.hash).Text();
	}

	std::string JsonStatus(const Status &s) {
		std::string devices;
		for (const DeviceStatus &d : s.devices)
			devices += (devices.empty() ? "" : ",") + Object()
			                                              .Add("depth", d.depth)
			                                              .Add("name", d.name)
			                                              .Add("type", d.type)
			                                              .Add("external", d.external)
			                                              .Add("virtual", d.is_virtual)
			                                              .Add("available", d.available)
			                                              .Add("detail", d.detail)
			                                              .Text();
		const TaskStatus &t = s.task;
		Object last;
		last.Add("line", s.last_command.line).Add("source", s.last_command.source);
		last.Add("ok", s.last_command.ok).Add("message", s.last_command.message);
		Object task;
		task.Add("state", Name(t.state)).Add("set", t.set).Add("selection", t.selection).Add("path", t.path);
		task.Add("action", t.action).Add("step", t.step).Add("steps", t.steps).Add("waiting", t.waiting);
		task.Add("succeeded", t.succeeded).Add("failed", t.failed).Add("last_result", t.last_result);
		task.Add("output", s.task_output);
		Object metrics;
		metrics.Add("temperature", s.metrics.temperature).Add("memory", s.metrics.memory).Add("battery", s.metrics.battery);
		Object all;
		all.Add("version", s.version).Add("uptime", static_cast<int>(s.uptime)).Add("state", Name(s.state));
		all.Add("fault", s.fault).Add("message", s.message).Add("face", s.face).Add("running", s.running);
		all.Raw("last_command", s.last_command.line.empty() ? "null" : last.Text()).Raw("task", task.Text());
		all.Raw("metrics", metrics.Text()).Raw("devices", "[" + devices + "]");
		return all.Text() + "\n";
	}
} // namespace bb
