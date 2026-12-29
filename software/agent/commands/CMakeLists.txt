target_sources(bb_modules PRIVATE CoreModule.cpp BasicModule.cpp CommandConfig.cpp)
bb_add_test(test_basic test_basic.cpp bb_modules)
