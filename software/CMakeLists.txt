cmake_minimum_required(VERSION 3.20)
project(bb VERSION 0.1.0 LANGUAGES CXX)

option(BB_BUILD_TESTS "Build the tests" ON)
option(BB_WARNINGS_AS_ERRORS "Treat compiler warnings in BB's code as errors (on in CI)" OFF)

if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 11)
	message(FATAL_ERROR "BB needs GCC 11 or newer. Use tools/build.sh, or pass -DCMAKE_CXX_COMPILER=g++-11.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# build/ is laid out like an installation, so both find the config folder the same way: ../share/bb from bin/.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/share")
file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/config" "${CMAKE_BINARY_DIR}/share/bb" SYMBOLIC)

add_library(bb_options INTERFACE)
# Missing initializers are fine: ProcessSpec and Command are meant to be written with only the first fields.
target_compile_options(bb_options INTERFACE -Wall -Wextra -Wpedantic -Wno-missing-field-initializers $<$<BOOL:${BB_WARNINGS_AS_ERRORS}>:-Werror>)
target_compile_definitions(bb_options INTERFACE BB_VERSION="${PROJECT_VERSION}")

enable_testing()
find_package(Threads REQUIRED) # for the tests: before glibc 2.34, threads are not part of the C library
include(cmake/Mrs.cmake)
include(cmake/Network.cmake)
include(cmake/Jpeg.cmake)

# bb_add_test(<name> <file in tests/> [libraries...]): one test program, run by ctest. Modules link bb_modules.
function(bb_add_test name source)
	if(BB_BUILD_TESTS)
		add_executable(${name} "${CMAKE_SOURCE_DIR}/tests/${source}")
		target_link_libraries(${name} PRIVATE bb_options bb_doctest ${ARGN} Threads::Threads)
		set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
		target_compile_definitions(${name} PRIVATE BB_SOURCE_DIR="${CMAKE_SOURCE_DIR}" BB_BIN_DIR="${CMAKE_BINARY_DIR}/bin")
		add_test(NAME ${name} COMMAND ${name})
		set_tests_properties(${name} PROPERTIES TIMEOUT 60)
	endif()
endfunction()

add_subdirectory(client)
add_subdirectory(agent)
add_subdirectory(devices)
add_subdirectory(audio)
add_subdirectory(camera)
add_subdirectory(display)
add_subdirectory(network)
add_subdirectory(llm)
add_subdirectory(voice)
add_subdirectory(world)
add_subdirectory(tests)

install(DIRECTORY config/ DESTINATION share/bb)
# Not in share/bb, which is only what the agent reads.
install(FILES autostart/bb-agent.service autostart/bb-display.service autostart/bb-network.service DESTINATION share/bb-autostart)
install(PROGRAMS autostart/bb-screen autostart/install.sh DESTINATION share/bb-autostart)
