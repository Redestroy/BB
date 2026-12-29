// help and status.
#include <algorithm>

#include "bb/Agent.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		std::string Synopsis(const Command &c) {
			return c.usage.empty() ? c.name : c.name + " " + c.usage;
		}

		class CoreModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				agent.Commands().Add(
				    {"help", "[COMMAND]", "lists the commands", [&agent](const Call &c) { return Help(agent, c); }, true});
				agent.Commands().Add(
				    {"status", "", "what BB is doing", [&agent](const Call &c) { return ShowStatus(agent, c); }, true});
				agent.Commands().Add({"status raw", "", "the same for programs, such as the display",
				                      [&agent](const Call &c) { return RawStatus(agent, c); }, true, false, true});
			}

		  private:
			static Outcome Help(Agent &agent, const Call &call) {
				std::string wanted;
				for (const std::string &word : call.args)
					wanted += (wanted.empty() ? "" : " ") + word;
				std::size_t width = 0;
				std::vector<const Command *> found;
				for (const auto &[name, command] : agent.Commands().All()) {
					// "help task" lists every command that starts with the word "task".
					if (!wanted.empty() && name != wanted && name.compare(0, wanted.size() + 1, wanted + " ") != 0)
						continue;
					found.push_back(&command);
					width = std::max(width, Synopsis(command).size());
				}
				if (found.empty())
					return Result::Error("unknown command '" + wanted + "'");
				for (const Command *command : found) {
					std::string line = Synopsis(*command);
					line.resize(width + 2, ' ');
					call.print(line + command->help);
				}
				return Result::Ok();
			}

			static Outcome RawStatus(Agent &agent, const Call &call) {
				for (const std::string &line : WriteStatus(agent.State()))
					call.print(line);
				return Result::Ok();
			}

			static Outcome ShowStatus(Agent &agent, const Call &call) {
				const Status &s = agent.State();
				if (!call.args.empty())
					return Result::Error("usage: status");
				call.print(std::string("agent:   ") + Name(s.state) + ", version " + s.version + ", up " +
				           std::to_string(static_cast<long>(s.uptime)) + " s");
				if (!s.fault.empty())
					call.print("fault:   " + s.fault);
				const MetricsStatus &m = s.metrics;
				std::string machine;
				const auto add = [&machine](const std::optional<int> &value, const std::string &unit) {
					if (value)
						machine += (machine.empty() ? "" : ", ") + std::to_string(*value) + unit;
				};
				add(m.temperature, " C");
				add(m.memory, "% of memory free");
				add(m.battery, "% battery");
				if (!machine.empty())
					call.print("machine: " + machine);
				if (!s.face.empty())
					call.print("face:    " + s.face);
				std::size_t faults = 0;
				for (const DeviceStatus &d : s.devices)
					faults += !d.available;
				call.print("devices: " + std::to_string(s.devices.size()) +
				           (faults ? ", " + std::to_string(faults) + " not available" : ""));
				std::string task = std::string("task:    ") + Name(s.task.state);
				for (std::size_t i = 0; i < s.task.path.size(); ++i)
					task += (i ? " > " : ", ") + s.task.path[i];
				call.print(task);
				if (!s.task.action.empty())
					call.print("step:    " + s.task.action);
				if (!s.task.last_result.empty())
					call.print("result:  " + s.task.last_result);
				for (const std::string &line : s.task_output)
					call.print("output:  " + line);
				for (const std::string &line : s.running)
					call.print("running: " + line);
				if (!s.last_command.line.empty())
					call.print("last:    " + s.last_command.line + ": " + (s.last_command.ok ? "ok" : "error") +
					           (s.last_command.message.empty() ? "" : ", " + s.last_command.message));
				return Result::Ok();
			}
		};
	} // namespace

	std::unique_ptr<Module> MakeCoreModule() {
		return std::make_unique<CoreModule>();
	}
} // namespace bb
