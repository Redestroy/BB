# What a program needs to talk to the agent, without MRS: the display links this too.
add_library(bb_client STATIC src/Text.cpp src/Status.cpp src/Protocol.cpp src/Client.cpp src/Config.cpp)
target_include_directories(bb_client PUBLIC include)
target_link_libraries(bb_client PRIVATE bb_options)

add_executable(bb src/main.cpp)
target_link_libraries(bb PRIVATE bb_options bb_client)
install(TARGETS bb DESTINATION bin)
