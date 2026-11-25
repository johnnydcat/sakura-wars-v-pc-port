add_executable(rvl_test rvl_test.cpp)
target_link_libraries(rvl_test PRIVATE swv_rvl)
target_include_directories(rvl_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../platform/rvl/src")
target_compile_features(rvl_test PRIVATE cxx_std_17)
if (WIN32)
  target_sources(rvl_test PRIVATE win32_weak_stubs.c)  # COFF: no weak undefined references
  target_link_options(rvl_test PRIVATE /LARGEADDRESSAWARE)  # MEM1/MEM2 at 0x80000000/0x90000000
endif()
