# swv_snd: PC replacement for nw4r::snd (a wave-sound player) + the game's AX/AI/MIX calls + SDL3 output.
# See docs/sound.md. Builds as part of the port (platform/CMakeLists.txt) or standalone:
#   cmake -S platform/snd -B build-snd -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake
cmake_minimum_required(VERSION 3.20)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(swv_snd C CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(SWV_SND_STANDALONE ON)
endif()

# CRI replacement (swv_cri_audio_pull is mixed into the output)
if (NOT TARGET swv_cri)
  set(SWV_CRI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../cri ${CMAKE_CURRENT_BINARY_DIR}/cri)
endif()

# SDL3: reuse aurora's target when aurora is part of the build, else the system lib32-sdl3 (the same
# library aurora links on Linux).
if (DEFINED AURORA_SDL3_TARGET AND TARGET ${AURORA_SDL3_TARGET})
  set(SWV_SND_SDL3 ${AURORA_SDL3_TARGET})
else()
  find_package(SDL3 CONFIG REQUIRED)
  set(SWV_SND_SDL3 SDL3::SDL3)
endif()

add_library(swv_snd STATIC
  src/snd_format.cpp
  src/snd_adpcm.cpp
  src/snd_engine.cpp
  src/snd_nw4r.cpp
  src/snd_ax.cpp
  src/snd_file.cpp
  src/snd_sdl.cpp
)
target_include_directories(swv_snd
  PUBLIC  include ${CMAKE_CURRENT_SOURCE_DIR}/../include
  PRIVATE src)
target_compile_features(swv_snd PUBLIC cxx_std_17)
find_package(Threads REQUIRED)
target_link_libraries(swv_snd PUBLIC swv_cri ${SWV_SND_SDL3} Threads::Threads)
target_compile_definitions(swv_snd PRIVATE _FILE_OFFSET_BITS=64)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(swv_snd PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof)
endif()

option(SWV_SND_BUILD_TESTS "Build tools/snd_test" ${SWV_SND_STANDALONE})
if (SWV_SND_BUILD_TESTS)
  add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../tools/snd_test ${CMAKE_CURRENT_BINARY_DIR}/snd_test)
endif()
