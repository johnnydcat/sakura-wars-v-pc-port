# Path-neutral release builds (-DSWV_RELEASE_BUILD=ON, set by tools/build_release.sh; docs/installer.md,
# "Release builds").
#
# Included by the top-level CMakeLists.txt before aurora, so that the directory-level options below reach every
# target of the tree: the port's own code, aurora, and what aurora fetches and builds from source (Dawn with
# abseil / SPIRV-Tools / Tint, fmt, SQLite, on Windows also SDL3, zlib, libpng, FreeType, zstd).
#
# What it does: no absolute path of the build machine ends up in an object file. Without it, every `__FILE__`
# (Dawn's and abseil's diagnostics, SDL's asserts) holds the full path of the source file, i.e. the home
# directory of whoever built the release.
#   * -ffile-prefix-map (clang-cl: /clang:-ffile-prefix-map) rewrites __FILE__, __builtin_FILE(),
#     std::source_location and debug/coverage paths:
#         <port checkout>           -> .          (the build directory inside it: ./build-release-<target>/...)
#         <build directory>         -> build      (only when it is outside the checkout)
#         <decomp checkout>         -> decomp
#         <xwin splat> (Windows)    -> xwin
#         <home directory>          -> home       (last resort, for anything else under it)
#     clang applies the longest matching prefix.
#   * Windows: /Brepro for compiles and links (no time stamps in COFF objects and PE headers).
#   * __DATE__ / __TIME__ follow SOURCE_DATE_EPOCH when the environment sets it (tools/build_release.sh does).
# Debug information is a matter of the build type: use Release (the script does), which has none.
include_guard(GLOBAL)

function(_swv_release_map out)
  set(_maps "")
  set(_seen "")
  math(EXPR _n "${ARGC} - 1")
  foreach (_i RANGE 1 ${_n} 2)
    math(EXPR _j "${_i} + 1")
    set(_from "${ARGV${_i}}")
    set(_to "${ARGV${_j}}")
    if (_from STREQUAL "")
      continue()
    endif ()
    # the path as given and with symbolic links resolved (the compiler sees whichever CMake passes on)
    get_filename_component(_real "${_from}" REALPATH)
    get_filename_component(_abs "${_from}" ABSOLUTE)
    foreach (_p IN ITEMS "${_abs}" "${_real}")
      string(REGEX REPLACE "/+$" "" _p "${_p}")
      if (_p STREQUAL "" OR _p IN_LIST _seen)
        continue()
      endif ()
      list(APPEND _seen "${_p}")
      list(APPEND _maps "${_p}=${_to}")
    endforeach ()
  endforeach ()
  set(${out} "${_maps}" PARENT_SCOPE)
endfunction()

set(_swv_build_map "")
string(FIND "${CMAKE_BINARY_DIR}/" "${CMAKE_SOURCE_DIR}/" _swv_in_tree)
if (NOT _swv_in_tree EQUAL 0)
  set(_swv_build_map "${CMAKE_BINARY_DIR}")
endif ()
set(_swv_xwin "")
if (WIN32 AND SWV_XWIN_DIR)
  set(_swv_xwin "${SWV_XWIN_DIR}")
endif ()
set(_swv_home "")
if (DEFINED ENV{HOME})
  set(_swv_home "$ENV{HOME}")
elseif (DEFINED ENV{USERPROFILE})
  file(TO_CMAKE_PATH "$ENV{USERPROFILE}" _swv_home)
endif ()

_swv_release_map(SWV_RELEASE_PATH_MAPS
  "${CMAKE_SOURCE_DIR}" "."
  "${_swv_build_map}" "build"
  "${SWV_DECOMP_DIR}" "decomp"
  "${_swv_xwin}" "xwin"
  "${_swv_home}" "home")

foreach (_m IN LISTS SWV_RELEASE_PATH_MAPS)
  if (MSVC)
    # clang-cl (cmake/windows.cmake refuses cl.exe). Not for RC: llvm-rc does not know the option.
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/clang:-ffile-prefix-map=${_m}>")
  else ()
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,ASM>:-ffile-prefix-map=${_m}>")
  endif ()
endforeach ()
if (MSVC)
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/Brepro>")
  add_link_options(/Brepro)
endif ()

# Optimisation level on Linux: CMake's Release default is -O3, but every run of the game so far was made with
# the developer configuration RelWithDebInfo, i.e. -O2 (build-g). The decompiled game code is sensitive to what
# the optimiser assumes (docs/compat_notes.md), and installer/package.py hands these flags to the user's
# compile of the game. A release therefore uses the tested level, for the whole tree. (clang-cl's Release is
# /O2 already; the Windows builds were always Release.)
if (NOT MSVC)
  set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")
  set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")
endif ()

if (NOT CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
  message(WARNING "SWV_RELEASE_BUILD with CMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}: a release is built with Release "
                  "(no debug information).")
endif ()
if (NOT "${SWV_DEFAULT_DATA_ROOT}" STREQUAL "")
  message(WARNING "SWV_RELEASE_BUILD with a default data root (${SWV_DEFAULT_DATA_ROOT}): pass "
                  "-DSWV_DEFAULT_DATA_ROOT= so that the path is not compiled into the program.")
endif ()
message(STATUS "swv: release build, path maps: ${SWV_RELEASE_PATH_MAPS}")
