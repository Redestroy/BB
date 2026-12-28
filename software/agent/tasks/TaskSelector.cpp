#include "TaskSelector.h"

namespace bb {
	namespace {
		class FileOrder : public TaskSelector {
		  public:
			std::string Name() const override { return "order"; }
			std::string Help() const override { return "in the order they were loaded"; }
			std::optional<std::size_t> Select(const std::vector<const MRS::Task::Task *> &, const MRS::Environment::Worldview &,
			                                  double) override {
				return 0;
			}
		};
	} // namespace

	TaskSelectors MakeTaskSelectors() {
		TaskSelectors all;
		all.push_back(std::make_unique<FileOrder>());
		return all;
	}
} // namespace bb
