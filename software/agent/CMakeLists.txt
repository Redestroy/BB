# The agent without its modules: what a module needs to compile, and what its tests link.
add_library(bb_agent_core STATIC
	src/Agent.cpp
	src/Command.cpp
	src/CommandRunner.cpp
	src/ConfigFile.cpp
	src/HeadNode.cpp
	src/Process.cpp
	src/SocketServer.cpp
	src/TaskCommands.cpp
)
target_include_directories(bb_agent_core PUBLIC include)
target_link_libraries(bb_agent_core PUBLIC bb_client mrs_core PRIVATE bb_options)

# The modules. Files of a module are listed in the CMakeLists.txt of its own folder.
add_library(bb_modules STATIC src/Modules.cpp)
target_link_libraries(bb_modules PUBLIC bb_agent_core PRIVATE bb_options)
add_subdirectory(commands)
add_subdirectory(tasks)
add_subdirectory(face)
add_subdirectory(llm)

add_executable(bb-agent src/main.cpp)
target_link_libraries(bb-agent PRIVATE bb_options bb_modules)
install(TARGETS bb-agent DESTINATION bin)
