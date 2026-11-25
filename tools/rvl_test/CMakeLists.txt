add_executable(rvl_test rvl_test.cpp)
target_link_libraries(rvl_test PRIVATE swv_rvl)
target_include_directories(rvl_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../platform/rvl/src")
target_compile_features(rvl_test PRIVATE cxx_std_17)
