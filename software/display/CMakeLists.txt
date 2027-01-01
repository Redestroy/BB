# Drawing and screens, without anything about BB: also for a display node in the agent, such as a screen on SPI.
add_library(bb_draw STATIC src/Font.cpp src/FontData.cpp src/Image.cpp src/PixelDisplay.cpp src/ScreenPort.cpp)
target_include_directories(bb_draw PUBLIC include)
target_link_libraries(bb_draw PRIVATE bb_options bb_client)

# The display program, as a library for its tests.
add_library(bb_display STATIC src/AgentLink.cpp src/AwarenessPage.cpp src/Face.cpp src/Input.cpp src/Keyboard.cpp src/Mood.cpp src/Settings.cpp src/Ui.cpp)
target_include_directories(bb_display PUBLIC src)
target_link_libraries(bb_display PUBLIC bb_draw bb_client PRIVATE bb_options bb_pictures)

add_executable(bb-display src/main.cpp)
target_link_libraries(bb-display PRIVATE bb_options bb_display)
install(TARGETS bb-display DESTINATION bin)

bb_add_test(test_display test_display.cpp bb_display bb_pictures)
