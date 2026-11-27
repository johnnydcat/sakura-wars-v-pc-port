# gfx_test: swv_gfx (game-ABI GX/VI/TPL/MTX/KPAD bridge) against real game textures, workstream F.
#
# Reuses an existing aurora build tree (default ../../build-aurora32, made by tools/aurora_smoke) instead of
# configuring aurora + Dawn again: its archives are renamed by platform/gfx (aurora_rename.py) and its
# third-party link line is taken from build.ninja.
#
#   cmake -S tools/gfx_test -B build-gfx32 -G Ninja \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake -DCMAKE_BUILD_TYPE=Release
#   ninja -C build-gfx32
#   build-gfx32/gfx_test --disc ../SakuraWarsVWii/DATA/files/DISK1 --shot 120:/tmp/shot.png
cmake_minimum_required(VERSION 3.27)
project(swv_gfx_test C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)

get_filename_component(SWV_PORT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(SWV_AURORA_BUILD_DIR "${SWV_PORT_DIR}/build-aurora32" CACHE PATH "existing aurora build tree")
set(SWV_DECOMP_DIR "${SWV_PORT_DIR}/../sakura-wars-so-long-my-love-sakens" CACHE PATH "decomp checkout")
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# aurora archives (without aurora_main: gfx_test has its own main)
file(GLOB SWV_GFX_AURORA_ARCHIVES "${SWV_AURORA_BUILD_DIR}/aurora/libaurora_*.a")
list(FILTER SWV_GFX_AURORA_ARCHIVES EXCLUDE REGEX "libaurora_main\\.a$")
execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ninja_link_libs.py" "${SWV_AURORA_BUILD_DIR}" aurora_smoke
  OUTPUT_VARIABLE SWV_GFX_AURORA_LINK_EXTRA OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
set(SWV_GFX_AURORA_INCLUDE_DIRS "${SWV_PORT_DIR}/extern/aurora/include")

add_subdirectory("${SWV_PORT_DIR}/platform/gfx" swv_gfx)

# the decomp's converter TUs, compiled with the game's flags (cmake/game.cmake)
set(_game_flags -std=gnu99 -malign-double -fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks -fcommon
    -include "${SWV_PORT_DIR}/platform/compat/pc_compat.h"
    -Wno-unknown-pragmas -Wno-ignored-pragmas -Wno-pragma-pack -Wno-varargs -Wno-implicit-function-declaration
    -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-incompatible-function-pointer-types
    -Wno-deprecated-non-prototype -Wno-return-mismatch -w)
set(_game_incs "${SWV_PORT_DIR}/platform/compat/include" "${SWV_DECOMP_DIR}/include"
    "${SWV_DECOMP_DIR}/build/SAKENS/include" "${SWV_DECOMP_DIR}/src")
add_library(gfx_test_conv OBJECT "${SWV_DECOMP_DIR}/src/auto/text_80398158.c" "${SWV_DECOMP_DIR}/src/auto/text_80399ADC.c")
target_compile_definitions(gfx_test_conv PRIVATE TARGET_PC=1 VERSION_SAKENS BUILD_VERSION=0)
target_include_directories(gfx_test_conv PRIVATE ${_game_incs})
target_compile_options(gfx_test_conv PRIVATE ${_game_flags})

add_executable(gfx_test host.cpp game_side.c stubs.c $<TARGET_OBJECTS:gfx_test_conv>)
target_include_directories(gfx_test PRIVATE "${SWV_PORT_DIR}/extern/aurora/include")
# only `#include "revolution/gx_wgpipe.h"` comes from the decomp (its include/ also has a CW stdarg.h)
target_compile_options(gfx_test PRIVATE "-iquote${SWV_DECOMP_DIR}/include")
target_compile_definitions(gfx_test PRIVATE TARGET_PC=1)
# host.cpp includes aurora.h (aurora_initialize & co. are not renamed); game_side.c sees only game_sdk.h
target_link_libraries(gfx_test PRIVATE swv_gfx m)
