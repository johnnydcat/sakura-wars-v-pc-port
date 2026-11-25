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

if (SWV_WITH_AURORA)
  include(cmake/aurora.cmake)              # workstream B: options, patches, Dawn from source
endif()

include(cmake/game.cmake OPTIONAL)          # workstream A
add_subdirectory(platform)                  # B/C/E platform layers

# Workstream G: the game executable. Links the game library (whole archive: every TU is part of the Wii
# executable, including ones only reached through .ctors / vtables) and the platform layers. aurora is
# linked only through swv_gfx's renamed swv_aurora::* archives (never aurora::* directly).
set(SWV_DEFAULT_DATA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../SakuraWarsVWii/DATA/files"
    CACHE PATH "Default game data root (the disc's files/ directory containing DISK1/)")
if (SWV_WITH_AURORA AND TARGET swv_game AND TARGET swv_gfx)
  add_executable(sakurawars5 src/main/main.cpp)
  target_compile_definitions(sakurawars5 PRIVATE SWV_DEFAULT_DATA_ROOT="${SWV_DEFAULT_DATA_ROOT}")
  # aurora's headers (aurora.h, SDL3) without linking the original archives
  target_link_libraries(sakurawars5 PRIVATE $<COMPILE_ONLY:aurora::core>)
  target_link_libraries(sakurawars5 PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,swv_game>"
    swv_gfx swv_snd swv_cri swv_rvl)
  # The Wii address map (0x80000000 / 0x90000000) must stay free: no PIE, so the executable image sits at
  # its fixed low address and the loader never places it over MEM1/MEM2.
  set_target_properties(sakurawars5 PROPERTIES POSITION_INDEPENDENT_CODE OFF)
  target_link_options(sakurawars5 PRIVATE -no-pie -Wl,--no-undefined)
endif()
