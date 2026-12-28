target_sources(bb_modules PRIVATE TaskModule.cpp TaskReader.cpp TaskRunner.cpp TaskSelector.cpp)
bb_add_test(test_tasks test_tasks.cpp bb_modules)
