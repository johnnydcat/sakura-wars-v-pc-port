# Workstream H: 32-bit Windows (clang-cl, i686-pc-windows-msvc). Included by the top-level CMakeLists.txt after
# the game and platform targets exist. See docs/windows_build.md.
#
# The game / platform CMake files are written for the GNU driver. Rather than forking them, this file
# translates the few GNU-only options on those targets into clang-cl spellings:
#   -include F            -> /FIF
#   -fno-exceptions       -> /EHs-c-   (the toolchain's /EHsc is on for everything else)
#   -fno-rtti             -> /GR-
#   -fno-strict-return    -> /clang:-fno-strict-return
#   -Wall / -Wextra       -> /clang:-Wall / /clang:-Wextra (clang-cl's -Wall is /Wall = -Weverything)
#   -malign-double        -> dropped: the MSVC x86 ABI already aligns double / long long struct members to 8,
#                            as PPC EABI does (pc_compat.h and swv_layout_check.c assert it).
# Everything else (-fcommon, -fwrapv, -fno-strict-aliasing, -fno-delete-null-pointer-checks, -ferror-limit,
# -fms-compatibility, -W...) is accepted by clang-cl as is.
include_guard(GLOBAL)

if (NOT MSVC OR NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
  message(FATAL_ERROR "The Windows build needs clang-cl (the game code uses GNU C extensions that cl.exe rejects). "
                      "Configure with -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl, or use "
                      "cmake/toolchain-i686-windows-clangcl.cmake when cross-compiling.")
endif ()

function(swv_msvc_translate_options target)
  if (NOT TARGET ${target})
    return()
  endif ()
  foreach (_prop COMPILE_OPTIONS INTERFACE_COMPILE_OPTIONS)
    get_target_property(_opts ${target} ${_prop})
    if (NOT _opts)
      continue()
    endif ()
    set(_new "")
    foreach (_o IN LISTS _opts)
      if (_o MATCHES "^SHELL:-include \"?([^\"]+)\"?$")
        set(_o "/FI${CMAKE_MATCH_1}")
      elseif (_o STREQUAL "-malign-double")
        continue()
      else ()
        string(REPLACE "-fno-exceptions" "/EHs-c-" _o "${_o}")
        string(REPLACE "-fno-rtti" "/GR-" _o "${_o}")
        string(REPLACE "-fno-strict-return" "/clang:-fno-strict-return" _o "${_o}")
        string(REGEX REPLACE "^-Wall$" "/clang:-Wall" _o "${_o}")
        string(REGEX REPLACE "^-Wextra$" "/clang:-Wextra" _o "${_o}")
      endif ()
      list(APPEND _new "${_o}")
    endforeach ()
    set_property(TARGET ${target} PROPERTY ${_prop} "${_new}")
  endforeach ()
endfunction()

foreach (_t swv_game swv_rvl swv_rvl_mem swv_rvl_layout swv_snd swv_cri swv_gfx sakurawars5)
  swv_msvc_translate_options(${_t})
endforeach ()

# clang-cl emulates MSVC 19.x, where a narrowing conversion in a braced initialiser is an error; the GNU driver's
# -fms-compatibility (MSVC version 0) leaves it a warning, which is what the game TUs were written against
# (`{0xFFFFFFFF}` into s32 fields, byte tables into plain char). Same code either way: the value is truncated.
if (TARGET swv_game)
  target_compile_options(swv_game PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wno-error=c++11-narrowing>)
endif ()

# MSVC's CRT spells some POSIX names with a leading underscore and warns about the "unsafe" C functions the
# platform code uses deliberately.
foreach (_t swv_rvl swv_snd swv_cri swv_gfx sakurawars5)
  if (TARGET ${_t})
    target_compile_definitions(${_t} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS NOMINMAX)
  endif ()
endforeach ()
