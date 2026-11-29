cmake_minimum_required(VERSION 3.25)
project(SakuraWarsV_PC C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)

# Matching decompilation checkout (game sources + headers)
set(SWV_DECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sakura-wars-so-long-my-love-sakens"
    CACHE PATH "Path to the Sakura Wars V decompilation")

if (NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "This port must be built as 32-bit (i686): game data and struct "
                      "layouts assume 4-byte pointers. Use the i686 toolchain file.")
endif()

option(SWV_WITH_AURORA "Build and link aurora (GX/VI/PAD/WPAD)" ON)

# The default data root is declared before cmake/release.cmake, which warns when a release build has one.
set(SWV_DEFAULT_DATA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../SakuraWarsVWii/DATA/files"
    CACHE PATH "Default game data root (the disc's files/ directory containing DISK1/)")

# Release builds (tools/build_release.sh): no absolute path of the build machine in any object, also not in
# aurora, Dawn and the other fetched dependencies. Must come before aurora is added.
option(SWV_RELEASE_BUILD "Path-neutral release build (file prefix maps, /Brepro)" OFF)
if (SWV_RELEASE_BUILD)
  include(cmake/release.cmake)
endif()

if (SWV_WITH_AURORA)
  include(cmake/aurora.cmake)              # workstream B: options, patches, Dawn from source
endif()

# OFF: platform layers and aurora only (CI: the game TUs need the decomp checkout and the assets its build
# extracts from the disc, so they cannot be built without game data).
option(SWV_WITH_GAME "Build the game library (swv_game) and the executable" ON)
if (SWV_WITH_GAME)
  include(cmake/game.cmake OPTIONAL)        # workstream A
endif()
add_subdirectory(platform)                  # B/C/E platform layers

# Workstream G: the game executable. Links the game library (whole archive: every TU is part of the Wii
# executable, including ones only reached through .ctors / vtables) and the platform layers. aurora is
# linked only through swv_gfx's renamed swv_aurora::* archives (never aurora::* directly).
if (SWV_WITH_AURORA AND TARGET swv_game AND TARGET swv_gfx)
  add_executable(sakurawars5 src/main/main.cpp src/main/dev_autobattle.cpp src/main/dev_cheats.cpp
                 src/main/pc_settings.cpp src/main/pc_options.cpp src/main/pc_log.cpp src/main/pc_backend.cpp)
  target_compile_definitions(sakurawars5 PRIVATE SWV_DEFAULT_DATA_ROOT="${SWV_DEFAULT_DATA_ROOT}")
  # aurora's headers (aurora.h, SDL3) without linking the original archives
  target_link_libraries(sakurawars5 PRIVATE $<COMPILE_ONLY:aurora::core>)
  target_link_libraries(sakurawars5 PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,swv_game>"
    swv_gfx swv_snd swv_cri swv_rvl)
  # The Wii address map (0x80000000 / 0x90000000) must stay free: no PIE, so the executable image sits at
  # its fixed low address and the loader never places it over MEM1/MEM2.
  set_target_properties(sakurawars5 PROPERTIES POSITION_INDEPENDENT_CODE OFF)
  if (WIN32)
    # Windows (docs/windows_build.md): /LARGEADDRESSAWARE gives the 32-bit process the 2-4 GB range, where MEM1 /
    # MEM2 are reserved with VirtualAlloc; the image keeps its fixed base (0x400000, no ASLR relocation).
    # The runtime DLL (webgpu_dawn.dll; SDL3 is linked statically, cmake/aurora.cmake) is copied next to the exe.
    target_link_options(sakurawars5 PRIVATE /LARGEADDRESSAWARE /DYNAMICBASE:NO /FIXED:NO)
    # The game declares printf-family functions itself (no <stdio.h>); in the UCRT they are header inlines, so
    # the out-of-line definitions come from legacy_stdio_definitions.lib.
    target_link_libraries(sakurawars5 PRIVATE legacy_stdio_definitions)
    include("${SWV_AURORA_DIR}/cmake/AuroraCopyRuntimeDLLs.cmake")
    aurora_copy_runtime_dlls(sakurawars5)
  else()
    target_link_options(sakurawars5 PRIVATE -no-pie -Wl,--no-undefined)
    set(SWV_EXE_EXTRA_LINK_FLAGS "" CACHE STRING "Extra link options for the executable (diagnostic builds, e.g. -fsanitize=address)")
    if (SWV_EXE_EXTRA_LINK_FLAGS)
      target_link_options(sakurawars5 PRIVATE ${SWV_EXE_EXTRA_LINK_FLAGS})
    endif()
  endif()
  # The pipeline pre-warm list (docs/gfx_bridge.md, "Pipelines and caches"): platform/gfx/pso_list.txt ->
  # initial_pipeline_cache.db next to the executable, where aurora looks for it. Not made (with a warning) when
  # the list was generated for another pipeline stamp than this build's.
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(_pso_list "${CMAKE_CURRENT_SOURCE_DIR}/platform/gfx/pso_list.txt")
  if (EXISTS "${_pso_list}")
    add_custom_command(
      OUTPUT "${CMAKE_BINARY_DIR}/initial_pipeline_cache.db"
      COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/pso_list.py" build "${_pso_list}"
              "${CMAKE_BINARY_DIR}/initial_pipeline_cache.db" --stamp-file "${CMAKE_BINARY_DIR}/pso_stamp.txt"
              --if-current
      DEPENDS "${_pso_list}" "${CMAKE_BINARY_DIR}/pso_stamp.txt" "${CMAKE_CURRENT_SOURCE_DIR}/tools/pso_list.py"
      COMMENT "Pipeline pre-warm list -> initial_pipeline_cache.db"
      VERBATIM)
    add_custom_target(swv_pso_list ALL DEPENDS "${CMAKE_BINARY_DIR}/initial_pipeline_cache.db")
    add_dependencies(sakurawars5 swv_pso_list)  # also when only the game is built (tools/build_release.sh)
  endif()
endif()

# Workstream H: clang-cl spellings of the game / platform options (docs/windows_build.md)
if (WIN32)
  include(cmake/windows.cmake)
endif()
