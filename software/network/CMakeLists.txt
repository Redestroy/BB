# The keys, also for `bb key`.
add_library(bb_keys STATIC src/Keys.cpp)
target_include_directories(bb_keys PUBLIC src)
target_link_libraries(bb_keys PRIVATE bb_options bb_client mbedcrypto)

# The program, as a library for its tests.
add_library(bb_network STATIC src/Assets.cpp src/Certificates.cpp src/Connections.cpp src/Json.cpp src/Server.cpp)
# cpp-httplib is one large header. Optimized fully, it needs too much of the Jetson's memory to compile.
set_source_files_properties(src/Server.cpp PROPERTIES COMPILE_OPTIONS -O1)
target_include_directories(bb_network PUBLIC src)
target_link_libraries(bb_network PUBLIC bb_keys bb_client bb_httplib PRIVATE bb_options)

add_executable(bb-network src/main.cpp)
target_link_libraries(bb-network PRIVATE bb_options bb_network)
install(TARGETS bb-network DESTINATION bin)
# For the PC. It is here too so that it can be copied from BB.
install(PROGRAMS tools/bb-sync.py DESTINATION share/bb-network)
