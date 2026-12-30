target_sources(bb_modules PRIVATE AlsaMicrophone.cpp Audio.cpp AudioModule.cpp Processors.cpp Wav.cpp)
# bb/Audio.h: the recent sound, for other modules.
target_include_directories(bb_modules PUBLIC include)
bb_add_test(test_audio test_audio.cpp bb_modules)
if(TARGET test_audio)
	target_include_directories(test_audio PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
