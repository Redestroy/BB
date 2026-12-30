# The usage log and the limits, which the agent reads too.
add_library(bb_llm_usage STATIC src/Usage.cpp)
target_include_directories(bb_llm_usage PUBLIC src)
target_link_libraries(bb_llm_usage PRIVATE bb_options)

# The program that asks a language model. A library too, for its tests.
add_library(bb_llm STATIC src/Backend.cpp src/Http.cpp src/Interpret.cpp src/Request.cpp)
# Large headers. Optimized fully, they need too much of the Jetson's memory to compile.
set_source_files_properties(src/Backend.cpp src/Http.cpp src/Interpret.cpp PROPERTIES COMPILE_OPTIONS -O1)
target_include_directories(bb_llm PUBLIC src)
target_link_libraries(bb_llm PUBLIC bb_llm_usage PRIVATE bb_options bb_client bb_httplib bb_json)

add_executable(bb-llm src/main.cpp)
target_link_libraries(bb-llm PRIVATE bb_options bb_llm)
install(TARGETS bb-llm DESTINATION bin)
