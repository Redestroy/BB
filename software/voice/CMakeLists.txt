target_sources(bb_modules PRIVATE VoiceConfig.cpp VoiceModule.cpp)
bb_add_test(test_voice test_voice.cpp bb_modules bb_llm_usage bb_httplib bb_json)
if(TARGET test_voice)
	add_dependencies(test_voice bb-llm)
	set_tests_properties(test_voice PROPERTIES TIMEOUT 120) # the sound plays at normal speed
endif()
install(PROGRAMS server/bb-speech.py DESTINATION share/bb-voice)
