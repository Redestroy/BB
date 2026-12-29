// The behaviour commands. They fill the head node's behaviour library from the .mrsb files in the config and assets folders.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>

#include "TaskReader.h"
#include "bb/Agent.h"
#include "bb/Modules.h"

namespace bb {
	namespace {
		namespace fs = std::filesystem;

		std::string Count(std::size_t n, const std::string &what) {
			return std::to_string(n) + " " + what + (n == 1 ? "" : "s");
		}

		// The .mrsb files in a folder and those below it, by path from there. Hidden ones are left out.
		std::vector<std::string> FindLibraries(const std::string &folder) {
			std::vector<std::string> files;
			std::error_code error; // a folder that is not there has no files
			for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
				const std::string name = it->path().filename().string();
				if (name[0] == '.')
					it.disable_recursion_pending();
				else if (it->path().extension() == ".mrsb")
					files.push_back(it->path().lexically_relative(folder).generic_string());
			}
			std::sort(files.begin(), files.end());
			return files;
		}

		class BehaviourModule : public Module {
		  public:
			void Setup(Agent &agent) override {
				reader_ = std::make_unique<TaskReader>(agent.StepCommands(), agent.Head().Functions());
				agent.Commands().Add({"behaviour load", "", "reads the behaviour libraries again, after a .mrsb file has changed",
				                      [this, &agent](const Call &c) { return Reload(agent, c); }});
				agent.Commands().Add({"behaviour list", "", "lists the behaviours that tasks can use",
				                      [this, &agent](const Call &c) { return List(agent, c); }, true});
			}
			// Not in Setup: the behaviours may use the commands of every module.
			void Start(Agent &agent) override {
				Load(agent);
				for (const File &file : files_)
					if (!file.error.empty())
						std::fprintf(stderr, "bb-agent: %s: %s\n", file.name.c_str(), file.error.c_str());
			}

		  private:
			struct File {
				std::string name;  // as a command would give it
				std::string error; // why nothing in it is loaded, or empty
				std::vector<MRS::Task::BehaviourEntry> entries;
			};

			// A file with a mistake is left out as a whole, and does not keep the others out.
			void Load(Agent &agent) {
				files_.clear();
				std::map<std::string, std::string> names; // of the behaviours, and the file each is in
				MRS::Task::BehaviourLibrary library;
				for (const std::string folder : {"", "assets/"})
					for (const std::string &path : FindLibraries(agent.Path(folder))) {
						File file{folder + path, "", {}};
						try {
							// What came from a device may do no more than a request from it.
							file.entries = reader_->BehavioursFromFile(agent.Path(file.name), !folder.empty());
							auto known = names;
							for (const auto &entry : file.entries) {
								if (entry.name.rfind("safety.", 0) == 0 || entry.name.rfind("bb.", 0) == 0)
									throw std::runtime_error("behaviour " + entry.name +
									                         ": names with safety. or bb. in front are taken");
								if (const auto [it, added] = known.emplace(entry.name, file.name); !added)
									throw std::runtime_error("behaviour " + entry.name + " is already in " + it->second);
							}
							names = std::move(known);
							for (const auto &entry : file.entries)
								library.Add(entry);
						} catch (const std::exception &e) {
							file.entries.clear();
							file.error = e.what();
						}
						files_.push_back(std::move(file));
					}
				agent.Head().SetLibrary(std::move(library));
			}

			Outcome Reload(Agent &agent, const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: behaviour load");
				if (agent.State().task.state != TaskState::STOPPED)
					return Result::Error("tasks are running; stop them first");
				Load(agent);
				std::size_t behaviours = 0, bad = 0;
				for (const File &file : files_) {
					behaviours += file.entries.size();
					bad += !file.error.empty();
					if (!file.error.empty())
						call.print(file.name + ": " + file.error);
				}
				if (bad)
					return Result::Error(Count(bad, "file") + " not loaded, because of mistakes; " +
					                     Count(behaviours, "behaviour") + " loaded from the others");
				return Result::Ok(Count(behaviours, "behaviour") + " loaded from " + Count(files_.size(), "file"));
			}

			Outcome List(Agent &agent, const Call &call) {
				if (!call.args.empty())
					return Result::Error("usage: behaviour list");
				const auto &profile = agent.Head().Controller().Profile();
				for (const File &file : files_) {
					call.print(file.name);
					if (!file.error.empty())
						call.print("  not loaded: " + file.error);
					for (const auto &entry : file.entries) {
						std::string line = "  " + entry.name + "  for " + entry.fulfils +
						                   (entry.qualifier == "any" ? "" : " " + entry.qualifier);
						if (!entry.behaviour->MeetsStaticRequirements(profile))
							line += "  (not usable: " + Missing(*entry.behaviour, profile) + ")";
						call.print(line);
					}
				}
				return Result::Ok(files_.empty() ? "there are no behaviour libraries" : "");
			}

			static std::string Missing(const MRS::Task::Task &behaviour, const MRS::Task::CapabilityProfile &profile) {
				std::vector<std::string> needed;
				behaviour.RequiredActions(needed);
				std::string missing;
				for (const std::string &action : std::set<std::string>(needed.begin(), needed.end()))
					if (!profile.actions.count(action))
						missing += (missing.empty() ? "" : ", ") + action;
				return missing.empty() ? "it needs a value or role that BB does not have" : "no device does " + missing;
			}

			std::unique_ptr<TaskReader> reader_;
			std::vector<File> files_;
		};
	} // namespace

	std::unique_ptr<Module> MakeBehaviourModule() {
		return std::make_unique<BehaviourModule>();
	}
} // namespace bb
