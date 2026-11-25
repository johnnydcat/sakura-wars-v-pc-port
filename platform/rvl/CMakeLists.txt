# swv_rvl: the Revolution OS platform layer (workstream E). See docs/rvl_platform.md.
# Part of the port build (platform/CMakeLists.txt), or standalone:
#   cmake -S platform/rvl -B build-rvl-sa -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake
cmake_minimum_required(VERSION 3.20)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(swv_rvl C CXX)
  set(CMAKE_C_STANDARD 11)
  set(CMAKE_CXX_STANDARD 17)
  set(SWV_RVL_STANDALONE ON)
  set(SWV_DECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../sakura-wars-so-long-my-love-sakens"
      CACHE PATH "Path to the Sakura Wars V decompilation")
endif()

set(_rvl_port_root "${CMAKE_CURRENT_SOURCE_DIR}/../..")

# The decomp's own MEM sources (exp heap, heap list, allocator), compiled unchanged.
# They see platform/rvl/shim first (a minimal revolution/os.h, <mem.h>, <cstddef>),
# then the SDK headers they were written against. Kept in their own object library
# so the shim never reaches the other TUs' include path.
set(_rvl_mem_src
  "${SWV_DECOMP_DIR}/src/RVL_SDK/mem/mem_expHeap.c"
  "${SWV_DECOMP_DIR}/src/RVL_SDK/mem/mem_heapCommon.c"
  "${SWV_DECOMP_DIR}/src/RVL_SDK/mem/mem_list.c"
  "${SWV_DECOMP_DIR}/src/RVL_SDK/mem/mem_allocator.c"
  src/mem_heap_ext.c)
add_library(swv_rvl_mem OBJECT ${_rvl_mem_src})
target_include_directories(swv_rvl_mem PRIVATE shim "${SWV_DECOMP_DIR}/include/sdk/rvl")
set_target_properties(swv_rvl_mem PROPERTIES POSITION_INDEPENDENT_CODE ON C_STANDARD 99)
target_compile_options(swv_rvl_mem PRIVATE -fno-strict-aliasing -Wno-multichar -Wno-int-conversion
  -Wno-incompatible-pointer-types -Wno-unused-function)

# Layout check: the decomp's game-facing headers, built like the game TUs.
add_library(swv_rvl_layout OBJECT src/layout_check.c)
target_include_directories(swv_rvl_layout PRIVATE "${SWV_DECOMP_DIR}/include")
target_compile_definitions(swv_rvl_layout PRIVATE TARGET_PC=1)
target_compile_options(swv_rvl_layout PRIVATE -malign-double)

add_library(swv_rvl STATIC
  src/mem_map.cpp
  src/os_sched.cpp
  src/os_misc.cpp
  src/dvd.cpp
  src/nand.cpp
  src/hbm_stub.c
  src/runtime.c
  $<TARGET_OBJECTS:swv_rvl_mem>
  $<TARGET_OBJECTS:swv_rvl_layout>)
target_include_directories(swv_rvl
  PUBLIC  include "${_rvl_port_root}/platform/include"
  PRIVATE src)
target_compile_features(swv_rvl PUBLIC cxx_std_17)
set_target_properties(swv_rvl PROPERTIES POSITION_INDEPENDENT_CODE ON)
# 64-bit file offsets on 32-bit glibc (fseeko). NOT -malign-double: see src/rvl_types.h.
target_compile_definitions(swv_rvl PRIVATE _FILE_OFFSET_BITS=64)
find_package(Threads REQUIRED)
target_link_libraries(swv_rvl PUBLIC Threads::Threads)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(swv_rvl PRIVATE -Wall -Wextra -Wno-unused-parameter -fno-strict-aliasing)
endif()

option(SWV_RVL_BUILD_TESTS "Build tools/rvl_test" ON)
if (SWV_RVL_BUILD_TESTS)
  add_subdirectory("${_rvl_port_root}/tools/rvl_test" "${CMAKE_CURRENT_BINARY_DIR}/rvl_test")
endif()
