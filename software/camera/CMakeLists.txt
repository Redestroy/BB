target_sources(bb_modules PRIVATE Camera.cpp CameraModule.cpp Jpeg.cpp Processors.cpp VirtualCamera.cpp)
# bb/Camera.h: the recent pictures, for other modules.
target_include_directories(bb_modules PUBLIC include)
target_link_libraries(bb_modules PRIVATE bb_jpeg)
add_dependencies(bb_modules bb_jpeg_build)
bb_add_test(test_camera test_camera.cpp bb_modules bb_jpeg)
if(TARGET test_camera)
	target_include_directories(test_camera PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
