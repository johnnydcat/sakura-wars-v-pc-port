add_executable(cri_test cri_test.cpp)
target_link_libraries(cri_test PRIVATE swv_cri)
target_compile_features(cri_test PRIVATE cxx_std_17)
