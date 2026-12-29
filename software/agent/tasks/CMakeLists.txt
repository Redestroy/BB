target_sources(bb_modules PRIVATE BehaviourModule.cpp TaskModule.cpp TaskReader.cpp TaskRunner.cpp TaskSelector.cpp)
bb_add_test(test_tasks test_tasks.cpp bb_modules)
bb_add_test(test_behaviours test_behaviours.cpp bb_modules)
bb_add_test(test_task_commands test_task_commands.cpp bb_modules)
