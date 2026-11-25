# 32-bit Windows (i686-pc-windows-msvc) cross build from Linux with clang-cl + lld-link against an
# xwin splat of the MSVC CRT and Windows SDK (docs/windows_build.md).
#
#   xwin --accept-license --arch x86 splat --output ~/.cache/xwin-x86
#   cmake -B build-win32 -G Ninja -DCMAKE_BUILD_TYPE=Release \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-windows-clangcl.cmake [-DSWV_XWIN_DIR=/path/to/splat]
#
# The splat directory: -DSWV_XWIN_DIR=..., else $ENV{XWIN_DIR}, else ~/.cache/xwin-x86. It must contain
# crt/{include,lib/x86} and sdk/{include/{ucrt,um,shared,winrt},lib/{um,ucrt}/x86}.
#
# On a real Windows machine (CI) do not use this file: open an x86 developer prompt (msvc-dev-cmd arch: x86)
# and configure with -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 10.0)
set(CMAKE_SYSTEM_PROCESSOR x86)

if (NOT SWV_XWIN_DIR)
  if (DEFINED ENV{XWIN_DIR} AND NOT "$ENV{XWIN_DIR}" STREQUAL "")
    set(SWV_XWIN_DIR "$ENV{XWIN_DIR}")
  else ()
    set(SWV_XWIN_DIR "$ENV{HOME}/.cache/xwin-x86")
  endif ()
endif ()
set(SWV_XWIN_DIR "${SWV_XWIN_DIR}" CACHE PATH "xwin splat (MSVC CRT + Windows SDK, x86)")
# try_compile() projects re-read this file: hand them the same splat.
set(ENV{XWIN_DIR} "${SWV_XWIN_DIR}")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES SWV_XWIN_DIR)
if (NOT EXISTS "${SWV_XWIN_DIR}/crt/include/vcruntime.h" OR NOT EXISTS "${SWV_XWIN_DIR}/sdk/include/um/windows.h")
  message(FATAL_ERROR "SWV_XWIN_DIR=${SWV_XWIN_DIR} is not an xwin x86 splat (crt/include, sdk/include/um)")
endif ()

set(_tgt i686-pc-windows-msvc)
set(CMAKE_C_COMPILER clang-cl)
set(CMAKE_CXX_COMPILER clang-cl)
set(CMAKE_C_COMPILER_TARGET ${_tgt})
set(CMAKE_CXX_COMPILER_TARGET ${_tgt})
set(CMAKE_ASM_MASM_COMPILER llvm-ml)   # only if a project enables ASM_MASM
set(CMAKE_LINKER lld-link)
set(CMAKE_AR llvm-lib)
set(CMAKE_RC_COMPILER llvm-rc)
set(CMAKE_MT llvm-mt)

set(_x "${SWV_XWIN_DIR}")
if (_x MATCHES " ")
  message(FATAL_ERROR "SWV_XWIN_DIR must not contain spaces (the paths go into CMAKE_<LANG>_FLAGS unquoted)")
endif ()
# /imsvc: system include dirs (warnings off, searched after -I), like the INCLUDE env var on Windows.
# Unquoted, and --target repeated in the flags: some projects (libpng's genout.cmake) run the compiler by hand
# with CMAKE_C_FLAGS split as a list and without CMAKE_C_COMPILER_TARGET.
set(_inc "--target=${_tgt} /imsvc${_x}/crt/include /imsvc${_x}/sdk/include/ucrt /imsvc${_x}/sdk/include/um \
/imsvc${_x}/sdk/include/shared /imsvc${_x}/sdk/include/winrt")
# -msse2 is the default for i686-pc-windows-msvc (/arch:SSE2); spelled out so x87 code is never chosen.
set(CMAKE_C_FLAGS_INIT   "${_inc} /arch:SSE2")
set(CMAKE_CXX_FLAGS_INIT "${_inc} /arch:SSE2 /EHsc")
# llvm-rc (through cmake's cmake_llvm_rc wrapper, which preprocesses with clang-cl) needs the SDK headers too.
set(CMAKE_RC_FLAGS_INIT "-I ${_x}/crt/include -I ${_x}/sdk/include/ucrt -I ${_x}/sdk/include/um -I ${_x}/sdk/include/shared")

set(_lib "/libpath:${_x}/crt/lib/x86 /libpath:${_x}/sdk/lib/um/x86 /libpath:${_x}/sdk/lib/ucrt/x86")
set(CMAKE_EXE_LINKER_FLAGS_INIT    "${_lib}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_lib}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_lib}")

# Static CRT (/MT): the exe then needs no vcruntime140/msvcp140 redistributable (and wine's builtin msvcp140
# is not used). Everything (Dawn, abseil, aurora, the game) shares the one runtime choice. An xwin splat has
# no debug CRT (libcmtd/ucrtd) unless made with --include-debug-libs, so even Debug builds use the release CRT,
# and try_compile() checks build Release.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
set(CMAKE_TRY_COMPILE_CONFIGURATION Release)

# Never pick up Linux host packages / headers.
set(CMAKE_FIND_ROOT_PATH "${_x}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Host pkg-config must not see the Linux .pc files.
set(ENV{PKG_CONFIG_LIBDIR} "${_x}/pkgconfig-none")
set(ENV{PKG_CONFIG_PATH} "")

set(Rust_CARGO_TARGET i686-pc-windows-msvc)
