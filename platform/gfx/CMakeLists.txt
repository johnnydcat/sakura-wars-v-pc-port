# swv_gfx: game-ABI GX / VI / TPL / MTX / KPAD-WPAD bridge to aurora (workstream F). See docs/gfx_bridge.md.
#
# The game's SDK symbols (GXInitTexObj, KPADRead, GXSetArray, ...) are defined here with the Wii ABI. aurora
# defines the same names with its own ABI, so every aurora archive is copied with its SDK symbols renamed to
# aurora_<name> (tools/aurora_rename.py, llvm-objcopy --redefine-syms) and the bridge calls those.
#
# Two modes:
#   * aurora targets present (top-level build with include(cmake/aurora.cmake)): renamed copies of every
#     aurora_* archive are made at build time and exposed as IMPORTED targets swv_aurora::<lib> (core, gx,
#     vi, pad, wpad, kpad, os, mtx, card, si, ms, gd, main) with the original link interfaces.
#     The executable links swv_gfx (which pulls swv_aurora::core/gx/vi/pad/wpad/kpad/mtx) and must NOT link
#     aurora::* directly; use swv_aurora::os / swv_aurora::main / swv_aurora::card if needed.
#   * prebuilt (tools/gfx_test): the parent sets SWV_GFX_AURORA_ARCHIVES (list of libaurora_*.a),
#     SWV_GFX_AURORA_INCLUDE_DIRS and SWV_GFX_AURORA_LINK_EXTRA (third-party libraries).
cmake_minimum_required(VERSION 3.27)  # $<COMPILE_ONLY:>

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(SWV_LLVM_OBJCOPY NAMES llvm-objcopy objcopy REQUIRED)
find_program(SWV_LLVM_NM NAMES llvm-nm nm REQUIRED)

set(_gen "${CMAKE_CURRENT_BINARY_DIR}/aurora_renamed")
# libaurora_core.a (Linux) / aurora_core.lib (Windows): the renamed copies keep the input file names.
set(_ar_pre "${CMAKE_STATIC_LIBRARY_PREFIX}")
set(_ar_suf "${CMAKE_STATIC_LIBRARY_SUFFIX}")
set(_names_h "${_gen}/swv_aurora_names.h")

set(_aurora_libs core gx vi pad wpad kpad os mtx card si ms gd main)
set(_archives "")
set(_outputs "${_names_h}" "${_gen}/aurora_renames.txt")
set(_deps "")
if (TARGET aurora_core)
  set(SWV_GFX_MODE "targets")
  foreach(_l IN LISTS _aurora_libs)
    if (TARGET aurora_${_l})
      list(APPEND _archives "$<TARGET_FILE:aurora_${_l}>")
      list(APPEND _outputs "${_gen}/${_ar_pre}aurora_${_l}${_ar_suf}")
      list(APPEND _deps aurora_${_l})
    endif ()
  endforeach ()
elseif (DEFINED SWV_GFX_AURORA_ARCHIVES)
  set(SWV_GFX_MODE "prebuilt")
  foreach(_a IN LISTS SWV_GFX_AURORA_ARCHIVES)
    get_filename_component(_n "${_a}" NAME)
    list(APPEND _archives "${_a}")
    list(APPEND _outputs "${_gen}/${_n}")
    list(APPEND _deps "${_a}")
  endforeach ()
else ()
  message(STATUS "swv_gfx: skipped (no aurora targets: SWV_WITH_AURORA=OFF, and no SWV_GFX_AURORA_ARCHIVES)")
  return()
endif ()

# 32-bit Windows (COFF) prefixes C symbols with `_`: GXBegin is `_GXBegin` in the archives.
set(_sym_prefix_args "")
if (WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(_sym_prefix_args --symbol-prefix _)
endif ()
add_custom_command(
  OUTPUT ${_outputs}
  COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora_rename.py"
          --objcopy "${SWV_LLVM_OBJCOPY}" --nm "${SWV_LLVM_NM}" --outdir "${_gen}" ${_sym_prefix_args} ${_archives}
  DEPENDS ${_deps} "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora_rename.py"
  COMMENT "Renaming aurora SDK symbols to aurora_*"
  VERBATIM)
add_custom_target(swv_aurora_rename DEPENDS ${_outputs})

add_library(swv_gfx STATIC
  src/gx_bridge.cpp
  src/gx_vertex.cpp
  src/gx_texobj.cpp
  src/vi.cpp
  src/tpl.cpp
  src/mtx.cpp
  src/input.cpp
  src/screenshot.cpp
  src/text_test.cpp
  src/stitch.cpp
  src/sprite_clamp.cpp
  src/pso.cpp
  "${_names_h}")
add_dependencies(swv_gfx swv_aurora_rename)
set_target_properties(swv_gfx PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
target_include_directories(swv_gfx
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/../include"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${_gen}")
target_compile_options(swv_gfx PRIVATE -Wall -Wno-unused-function)
if (SWV_PSO_STAMP)  # cmake/aurora.cmake: layout stamp of the pipeline configurations (pso.cpp)
  target_compile_definitions(swv_gfx PRIVATE "SWV_PSO_STAMP=\"${SWV_PSO_STAMP}\"")
endif ()

if (SWV_GFX_MODE STREQUAL "targets")
  # aurora's headers and defines (TARGET_PC, REVOLUTION, AURORA, SDL3 include dirs) without linking the
  # original archives
  target_link_libraries(swv_gfx PRIVATE $<COMPILE_ONLY:aurora::core> $<COMPILE_ONLY:aurora::gx>
                                        $<COMPILE_ONLY:aurora::vi> $<COMPILE_ONLY:aurora::kpad>)
  foreach(_l IN LISTS _aurora_libs)
    if (TARGET aurora_${_l})
      add_library(swv_aurora_${_l} STATIC IMPORTED GLOBAL)
      add_library(swv_aurora::${_l} ALIAS swv_aurora_${_l})
      set_target_properties(swv_aurora_${_l} PROPERTIES IMPORTED_LOCATION "${_gen}/${_ar_pre}aurora_${_l}${_ar_suf}")
      get_target_property(_ill aurora_${_l} INTERFACE_LINK_LIBRARIES)
      if (_ill)
        string(REPLACE "aurora::" "swv_aurora::" _ill "${_ill}")
        set_target_properties(swv_aurora_${_l} PROPERTIES INTERFACE_LINK_LIBRARIES "${_ill}")
      endif ()
      add_dependencies(swv_aurora_${_l} swv_aurora_rename)
    endif ()
  endforeach ()
  # aurora_core and aurora_gx reference each other: link the renamed archives as a rescanned group
  if (MSVC)
    # link.exe / lld-link resolve symbols across all archives regardless of order (no RESCAN feature)
    target_link_libraries(swv_gfx PUBLIC swv_aurora::core swv_aurora::gx swv_aurora::vi swv_aurora::pad
                                         swv_aurora::wpad swv_aurora::kpad swv_aurora::mtx)
  else ()
    target_link_libraries(swv_gfx PUBLIC
      "$<LINK_GROUP:RESCAN,swv_aurora::core,swv_aurora::gx,swv_aurora::vi,swv_aurora::pad,swv_aurora::wpad,swv_aurora::kpad,swv_aurora::mtx>")
  endif ()
else ()
  target_include_directories(swv_gfx PRIVATE ${SWV_GFX_AURORA_INCLUDE_DIRS})
  target_compile_definitions(swv_gfx PRIVATE AURORA TARGET_PC=1 REVOLUTION=1)
  set(_renamed "")
  foreach(_a IN LISTS SWV_GFX_AURORA_ARCHIVES)
    get_filename_component(_n "${_a}" NAME)
    list(APPEND _renamed "${_gen}/${_n}")
  endforeach ()
  # archives reference each other: link them as a group
  target_link_libraries(swv_gfx PUBLIC "-Wl,--start-group" ${_renamed} "-Wl,--end-group" ${SWV_GFX_AURORA_LINK_EXTRA})
  set(SWV_AURORA_RENAMED_LIBS ${_renamed} PARENT_SCOPE)
endif ()
