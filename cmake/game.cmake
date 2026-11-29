# Workstream A: the game translation units of the decomp (src/auto, src/auto_data, src/Izumi), compiled
# for i686 with Clang into the static library `swv_game`. See docs/compat_notes.md.

set(SWV_DECOMP_SRC "${SWV_DECOMP_DIR}/src")
set(SWV_DECOMP_VERSION "SAKENS" CACHE STRING "Decomp game version (build/<version>/include holds dtk-extracted assets)")
set(SWV_COMPAT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform/compat")
set(SWV_XFORM "${CMAKE_CURRENT_SOURCE_DIR}/tools/pc_xform.py")
set(SWV_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/swv_game_gen")

if (NOT EXISTS "${SWV_DECOMP_SRC}/auto")
  message(FATAL_ERROR "SWV_DECOMP_DIR (${SWV_DECOMP_DIR}) does not contain src/auto")
endif()
if (NOT EXISTS "${SWV_DECOMP_DIR}/build/${SWV_DECOMP_VERSION}/include/assets")
  message(WARNING "${SWV_DECOMP_DIR}/build/${SWV_DECOMP_VERSION}/include/assets is missing: run the decomp's "
                  "`ninja` once so that dtk extracts the asset includes some game TUs #include.")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# tools/abi_check.py and editor tooling read compile_commands.json
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Game-code ABI flags. PPC EABI (and MSVC x86) align double / long long struct members to 8; i386 SysV
# Linux only with -malign-double. It is applied to the game TUs only (PRIVATE), never to aurora or code that
# shares structs with libc. A platform-layer TU that shares an SDK struct with s64/f64 members with the game
# (OSAlarm, OSThread, ...) must lay it out the same way: compile that TU with -malign-double too, or add
# explicit alignas(8) on those members. pc_compat.h and swv_layout_check.c static-assert the layout.
# TARGET_PC=1 is spelled exactly as aurora defines it publicly, so the two never conflict.
set(SWV_GAME_ABI_FLAGS -malign-double -fno-strict-aliasing -fwrapv)
# Semantics mwcc gave the decomp and clang would otherwise optimise on:
#  -fno-strict-return: many M2C_UNK (int) C++ functions fall off their end; clang -O2 treats that path as
#   unreachable and drops branches and even the `ret` (control runs into the next function).
#  -fno-delete-null-pointer-checks: decomp code tests pointers after deriving them (`&p->f != 0`).
set(SWV_GAME_SEMANTIC_FLAGS $<$<COMPILE_LANGUAGE:CXX>:-fno-strict-return> -fno-delete-null-pointer-checks)

file(GLOB SWV_GAME_SOURCES CONFIGURE_DEPENDS
  "${SWV_DECOMP_SRC}/auto/*.c" "${SWV_DECOMP_SRC}/auto/*.cpp"
  "${SWV_DECOMP_SRC}/auto_data/*.c" "${SWV_DECOMP_SRC}/auto_data/*.cpp"
  "${SWV_DECOMP_SRC}/Izumi/*.c" "${SWV_DECOMP_SRC}/Izumi/*.cpp")
list(SORT SWV_GAME_SOURCES)
# nw4r::snd TUs that platform/snd (swv_snd) replaces: their symbols come from libswv_snd.a (keeping them would
# clash). The nw4r math/ut TUs (80293270, 8029327C, 802932C0, 802932CC, 80293300, 802935B0) stay. Checked with
# llvm-nm: the 21 symbols the rest of the game takes from these 12 are all defined by libswv_snd.a.
set(SWV_GAME_EXCLUDED_TUS 80293760 8029B7C0 8029D120 8029F370 802A2530 802A4370 802A6A80 802A6DE0 802A7840
    802AB770 802AF6C0 802AFB70)
foreach(_t IN LISTS SWV_GAME_EXCLUDED_TUS)
  list(FILTER SWV_GAME_SOURCES EXCLUDE REGEX "/text_${_t}\\.(c|cpp)$")
endforeach()

# TUs that tools/pc_xform.py must rewrite: mixed C/C++ (`#pragma cplusplus on`, also through headers),
# and `.ctors` entries. The scan runs at configure time (sources are globbed with CONFIGURE_DEPENDS).
set(_swv_scan "${CMAKE_CURRENT_BINARY_DIR}/swv_xform_scan.cmake")
execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${SWV_XFORM}" --scan "${_swv_scan}" ${SWV_GAME_SOURCES}
          -I "${SWV_DECOMP_DIR}/include" "${SWV_DECOMP_SRC}"
  RESULT_VARIABLE _swv_scan_rc)
if (NOT _swv_scan_rc EQUAL 0)
  message(FATAL_ERROR "pc_xform.py --scan failed")
endif()
include("${_swv_scan}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SWV_XFORM}")

set(_swv_srcs "")
foreach(_src IN LISTS SWV_GAME_SOURCES)
  file(RELATIVE_PATH _rel "${SWV_DECOMP_SRC}" "${_src}")
  if (_src IN_LIST SWV_XFORM_CXX)
    set(_out "${SWV_GEN_DIR}/${_rel}pp")          # mixed C/C++ file: compiled as C++
    set(_flag --cxx)
  elseif (_src IN_LIST SWV_XFORM_PLAIN)
    set(_out "${SWV_GEN_DIR}/${_rel}")
    set(_flag "")
  else()
    list(APPEND _swv_srcs "${_src}")
    continue()
  endif()
  add_custom_command(OUTPUT "${_out}"
    COMMAND "${Python3_EXECUTABLE}" "${SWV_XFORM}" "${_src}" "${_out}" ${_flag}
    DEPENDS "${_src}" "${SWV_XFORM}"
    COMMENT "pc_xform ${_rel}" VERBATIM)
  list(APPEND _swv_srcs "${_out}")
endforeach()
file(MAKE_DIRECTORY "${SWV_GEN_DIR}/auto" "${SWV_GEN_DIR}/auto_data" "${SWV_GEN_DIR}/Izumi")

# ldscript.tpl aliases (workstream A2, docs/compat_notes.md "C++ ABI"): the mwcc thunks the game names are generated
# as i386 asm; the other alias kinds are resolved in the decomp sources (TARGET_PC). The tool also prints the table.
set(SWV_LDSCRIPT_TPL "${SWV_DECOMP_DIR}/config/${SWV_DECOMP_VERSION}/ldscript.tpl")
set(SWV_THUNKS_C "${CMAKE_CURRENT_BINARY_DIR}/swv_game_gen/swv_cxx_thunks.c")
add_custom_command(OUTPUT "${SWV_THUNKS_C}"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/ldscript_aliases.py" "${SWV_DECOMP_DIR}"
          "${SWV_THUNKS_C}" --version "${SWV_DECOMP_VERSION}" --report "${CMAKE_CURRENT_BINARY_DIR}/swv_ldscript_aliases.txt"
  DEPENDS "${SWV_LDSCRIPT_TPL}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/ldscript_aliases.py"
  COMMENT "ldscript_aliases: mwcc thunks" VERBATIM)

add_library(swv_game STATIC ${_swv_srcs} "${SWV_COMPAT_DIR}/src/swv_layout_check.c"
  "${SWV_COMPAT_DIR}/src/swv_cxx_layout_check.cpp" "${SWV_COMPAT_DIR}/src/swv_snd_tables.c" "${SWV_THUNKS_C}")
target_compile_options(swv_game PRIVATE ${SWV_GAME_ABI_FLAGS} ${SWV_GAME_SEMANTIC_FLAGS})
# Dev/diagnostic builds only (e.g. "-fsanitize=address;-fsanitize-recover=address" for a sanitizer pass over the
# game TUs; the executable then also needs SWV_EXE_EXTRA_LINK_FLAGS). Empty by default.
set(SWV_GAME_EXTRA_FLAGS "" CACHE STRING "Extra compile options for the game TUs (diagnostic builds)")
if (SWV_GAME_EXTRA_FLAGS)
  target_compile_options(swv_game PRIVATE ${SWV_GAME_EXTRA_FLAGS})
endif()
target_compile_definitions(swv_game PUBLIC TARGET_PC=1)
set_target_properties(swv_game PROPERTIES C_STANDARD 99 C_EXTENSIONS ON CXX_STANDARD 17 CXX_EXTENSIONS ON)

# compat/include first: its stdarg.h replaces the decomp's CW one (same include guard).
target_include_directories(swv_game PRIVATE
  "${SWV_COMPAT_DIR}/include"
  "${SWV_DECOMP_DIR}/include"
  "${SWV_DECOMP_DIR}/build/${SWV_DECOMP_VERSION}/include"
  "${SWV_DECOMP_SRC}")

target_compile_definitions(swv_game PRIVATE BUILD_VERSION=0 VERSION_${SWV_DECOMP_VERSION} NDEBUG=1)

target_compile_options(swv_game PRIVATE
  "SHELL:-include \"${SWV_COMPAT_DIR}/pc_compat.h\""
  -fno-exceptions
  $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
  # C tentative definitions (`u8 X_vtbl[];`) are common symbols, as with mwcc; a real definition elsewhere wins.
  $<$<COMPILE_LANGUAGE:C>:-fcommon>
  # CodeWarrior pragmas (#pragma push/pop/cplusplus/global_optimizer/force_active/...) are ignored.
  -Wno-unknown-pragmas -Wno-ignored-pragmas -Wno-pragma-pack -Wno-varargs
  $<$<COMPILE_LANGUAGE:CXX>:-Wno-register>
  # mwcc C accepted these; clang >= 16 makes them errors by default. They are kept as warnings.
  $<$<COMPILE_LANGUAGE:C>:-Wno-error=implicit-function-declaration>
  $<$<COMPILE_LANGUAGE:C>:-Wno-error=implicit-int>
  $<$<COMPILE_LANGUAGE:C>:-Wno-error=int-conversion>
  $<$<COMPILE_LANGUAGE:C>:-Wno-error=incompatible-pointer-types>
  $<$<COMPILE_LANGUAGE:C>:-Wno-error=incompatible-function-pointer-types>
  -Wno-error=return-mismatch
  -ferror-limit=0
  # mwcc C++ converts function pointers to void * implicitly (vtable tables); clang does so under MSVC compat.
  $<$<COMPILE_LANGUAGE:CXX>:-fms-compatibility>
)

# Diagnostic build: turn the C leniencies above back into errors, so the remaining implicit declarations,
# unprototyped `()` calls (dropped register-passed arguments, float->double promotion) and mismatched
# declarations are listed mechanically: cmake -DSWV_STRICT_PROTOTYPES=ON, then ninja -k 0 swv_game.
# The call-count check for C++ TUs and across TUs is tools/proto_mismatch.py --calls.
option(SWV_STRICT_PROTOTYPES "Make implicit/unprototyped/mismatched declarations in game C TUs errors" OFF)
if (SWV_STRICT_PROTOTYPES)
  target_compile_options(swv_game PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration>
    $<$<COMPILE_LANGUAGE:C>:-Werror=deprecated-non-prototype>
    $<$<COMPILE_LANGUAGE:C>:-Werror=int-conversion>
    $<$<COMPILE_LANGUAGE:C>:-Werror=incompatible-function-pointer-types>
    $<$<COMPILE_LANGUAGE:C>:-Werror=incompatible-library-redeclaration>
    -Werror=return-mismatch)
endif()
