# swv_cri: PC replacement for the CRI middleware (ADXT/ADXF/AFS, Sofdec mwPly). See docs/cri.md.
# Builds as part of the port (platform/CMakeLists.txt) or standalone:
#   cmake -S platform/cri -B build-cri -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake
cmake_minimum_required(VERSION 3.20)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(swv_cri C CXX)
  set(CMAKE_C_STANDARD 11)
  set(CMAKE_CXX_STANDARD 17)
  set(SWV_CRI_STANDALONE ON)
endif()

add_library(swv_cri STATIC
  src/cri_core.cpp
  src/chunk_repair.cpp
  src/mixer.cpp
  src/adx.cpp
  src/afs.cpp
  src/sfd.cpp
  src/pl_mpeg_impl.c
  src/adxf.cpp
  src/adxt.cpp
  src/mwply.cpp
  src/adxm.cpp
)
target_include_directories(swv_cri
  PUBLIC  include "${CMAKE_CURRENT_SOURCE_DIR}/../include"
  PRIVATE src third_party/pl_mpeg)
target_compile_features(swv_cri PUBLIC cxx_std_17)
set_target_properties(swv_cri PROPERTIES POSITION_INDEPENDENT_CODE ON)
find_package(Threads REQUIRED)
target_link_libraries(swv_cri PUBLIC Threads::Threads)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(swv_cri PRIVATE -Wall -Wextra -Wno-unused-parameter
    $<$<COMPILE_LANGUAGE:C>:-Wno-sign-compare -Wno-implicit-fallthrough>)
  # pl_mpeg is third-party: keep its warnings out of the way
  set_source_files_properties(src/pl_mpeg_impl.c PROPERTIES COMPILE_OPTIONS "-w")
endif()
# 64-bit file offsets on 32-bit glibc (fseeko/ftello)
target_compile_definitions(swv_cri PRIVATE _FILE_OFFSET_BITS=64)

# Test tools (tools/cri_test) when built standalone or when asked for.
option(SWV_CRI_BUILD_TESTS "Build tools/cri_test" ${SWV_CRI_STANDALONE})
if (SWV_CRI_BUILD_TESTS)
  add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../tools/cri_test ${CMAKE_CURRENT_BINARY_DIR}/cri_test)
endif()
