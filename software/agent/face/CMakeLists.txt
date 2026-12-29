target_sources(bb_modules PRIVATE FaceModule.cpp)
bb_add_test(test_face test_face.cpp bb_modules)
