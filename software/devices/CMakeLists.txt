target_sources(bb_modules PRIVATE DeviceModule.cpp Linux.cpp Scan.cpp Tree.cpp)
# bb/Devices.h: the device nodes that other modules use.
target_include_directories(bb_modules PUBLIC include)
bb_add_test(test_devices test_devices.cpp bb_modules)
