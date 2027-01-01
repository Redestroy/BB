# What a program needs to talk to the agent, without MRS: the display links this too.
add_library(bb_client STATIC src/Text.cpp src/Status.cpp src/Protocol.cpp src/Client.cpp src/Config.cpp src/KeyFile.cpp src/Picture.cpp src/Awareness.cpp src/WavFile.cpp)
target_include_directories(bb_client PUBLIC include)
target_link_libraries(bb_client PRIVATE bb_options)

# bb_keys, for `bb key`, is in software/network.
add_executable(bb src/main.cpp)
target_link_libraries(bb PRIVATE bb_options bb_client bb_keys)
install(TARGETS bb DESTINATION bin)
