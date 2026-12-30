# Reading JPEG pictures, without anything about BB: the display uses it too.
add_library(bb_pictures STATIC Jpeg.cpp)
target_include_directories(bb_pictures PUBLIC include)
target_link_libraries(bb_pictures PRIVATE bb_options PUBLIC bb_jpeg)
add_dependencies(bb_pictures bb_jpeg_build)

target_sources(bb_modules PRIVATE Camera.cpp CameraModule.cpp Photo.cpp PipelineCamera.cpp Processors.cpp Tool.cpp VirtualCamera.cpp Watch.cpp)
# bb/Camera.h: the recent pictures, for other modules.
target_include_directories(bb_modules PUBLIC include)
target_link_libraries(bb_modules PRIVATE bb_pictures)
bb_add_test(test_camera test_camera.cpp bb_modules bb_pictures)
if(TARGET test_camera)
	target_include_directories(test_camera PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
