# Standalone aurora smoke test (workstream B).
#
#   cmake -S tools/aurora_smoke -B build-aurora32 -G Ninja \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake -DCMAKE_BUILD_TYPE=Release
#   ninja -C build-aurora32 aurora_smoke
cmake_minimum_required(VERSION 3.25)
project(aurora_smoke C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)

include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/aurora.cmake)

add_executable(aurora_smoke smoke.c)
target_link_libraries(aurora_smoke PRIVATE
  aurora::core aurora::gx aurora::main aurora::vi aurora::os aurora::mtx
  aurora::pad aurora::wpad aurora::kpad aurora::card)
