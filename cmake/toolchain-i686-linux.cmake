# 32-bit (i686) Linux build on an x86_64 Arch host using the lib32-* packages.
#
#   cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake
#
# Headers come from the 64-bit packages in /usr/include (they are multilib-safe
# on Arch); libraries come from /usr/lib32.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR i686)

set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_ASM_COMPILER clang)

set(CMAKE_C_FLAGS_INIT   "-m32 -msse2 -mfpmath=sse")
set(CMAKE_CXX_FLAGS_INIT "-m32 -msse2 -mfpmath=sse")
set(CMAKE_ASM_FLAGS_INIT "-m32")
set(CMAKE_EXE_LINKER_FLAGS_INIT    "-m32")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-m32")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "-m32")

# pkg-config must only ever see the 32-bit .pc files.
set(ENV{PKG_CONFIG_LIBDIR} "/usr/lib32/pkgconfig:/usr/share/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")

# Arch multilib: 32-bit libs live in /usr/lib32. CMake searches lib32 variants
# first when CMAKE_SIZEOF_VOID_P == 4 (FIND_LIBRARY_USE_LIB32_PATHS).
set(CMAKE_LIBRARY_ARCHITECTURE "")
set(CMAKE_LIBRARY_PATH /usr/lib32)
set(CMAKE_PREFIX_PATH /usr/lib32/cmake)

# /usr/lib/cmake holds 64-bit-only CMake package configs (abseil, fmt, ...).
# They would happily be picked up and then fail at link time, so keep aurora
# from finding them; it falls back to fetching and building those from source.
foreach(_pkg absl fmt xxHash Tracy)
  set(CMAKE_DISABLE_FIND_PACKAGE_${_pkg} ON CACHE BOOL "64-bit only on host")
endforeach()

set(Rust_CARGO_TARGET i686-unknown-linux-gnu)
