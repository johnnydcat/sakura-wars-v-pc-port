# aurora (extern/aurora) configuration for the Sakura Wars V port.
#
# include(cmake/aurora.cmake) from a top-level project instead of calling
# add_subdirectory(extern/aurora) directly. It
#   * picks the options this port needs (Wii/RVL mode, no DVD/THP),
#   * forces Dawn to be built from source (no 32-bit prebuilt packages exist),
#   * trims Dawn to Vulkan+Null on Linux (D3D12/D3D11/Vulkan+Null on Windows),
#   * applies the patches in cmake/patches/ to aurora and Dawn.
#
# Afterwards the targets aurora::core, aurora::gx, aurora::main, aurora::vi,
# aurora::pad, aurora::wpad, aurora::kpad, aurora::os, aurora::mtx,
# aurora::card (and aurora::si, aurora::ms, aurora::gd) are available.
include_guard(GLOBAL)

set(SWV_AURORA_DIR "${CMAKE_CURRENT_LIST_DIR}/../extern/aurora")
get_filename_component(SWV_AURORA_DIR "${SWV_AURORA_DIR}" ABSOLUTE)
set(SWV_PATCH_DIR "${CMAKE_CURRENT_LIST_DIR}/patches")

if (NOT EXISTS "${SWV_AURORA_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "extern/aurora is missing. Run: git submodule update --init --recursive")
endif ()

# ── aurora options ────────────────────────────────────────────────────────────
set(AURORA_RVL ON CACHE BOOL "Wii (Revolution) SDK behaviour")
set(AURORA_ENABLE_GX ON CACHE BOOL "")
set(AURORA_ENABLE_DVD OFF CACHE BOOL "DVD via nod (needs Rust); the port reads extracted files instead")
set(AURORA_ENABLE_CARD ON CACHE BOOL "")
set(AURORA_ENABLE_THP OFF CACHE BOOL "THP video decoder (the game uses Sofdec, not THP)")
set(AURORA_ENABLE_RMLUI OFF CACHE BOOL "")
set(AURORA_ENABLE_EXAMPLES OFF CACHE BOOL "")
set(AURORA_ENABLE_TESTS OFF CACHE BOOL "")

# Dawn: no prebuilt 32-bit packages, so always build from source.
if (CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(AURORA_DAWN_PROVIDER vendor CACHE STRING "" FORCE)
endif ()  # 64-bit (comparison/debug builds only) may use aurora's prebuilt package
if (WIN32)
  # SDL3 from source, linked statically with the static CRT: the exe then needs no SDL3.dll. (aurora's prebuilt
  # SDL3-windows-x86 package works too, -DAURORA_SDL3_PROVIDER=package -DAURORA_SDL3_LINKAGE=shared, but its
  # SDL3.dll imports VCRUNTIME140.dll, i.e. needs the VC++ x86 redistributable on the user's machine.)
  set(AURORA_SDL3_PROVIDER vendor CACHE STRING "")
  set(AURORA_SDL3_LINKAGE static CACHE STRING "")
  # aurora builds zlib and libpng shared on Windows when BUILD_SHARED_LIBS is not defined yet, which is the case in
  # a first configure only (a later one finds BUILD_SHARED_LIBS=OFF in the cache): a fresh build directory then made
  # an exe that needs libpng16.dll (found by the release pipeline's clean build, session 20). Defined here, so the
  # first configure is like every later one: zlib and libpng static, only webgpu_dawn.dll next to the exe.
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "")
elseif (SWV_RELEASE_BUILD)
  # Release builds (tools/build_release.sh, the release pipeline): SDL3 from source (aurora's pinned tag), linked
  # statically into the platform part, so that the installed game does not need the distribution's 32-bit SDL3,
  # which Debian 12 and Ubuntu 22.04 / 24.04 do not have at all (docs/release.md, "Linux: SDL3"). SDL loads X11,
  # Wayland, the audio servers and Vulkan with dlopen, so the game still runs on whatever the desktop has.
  set(AURORA_SDL3_PROVIDER vendor CACHE STRING "")
  set(AURORA_SDL3_LINKAGE static CACHE STRING "")
else ()
  set(AURORA_SDL3_PROVIDER system CACHE STRING "")  # lib32-sdl3 (shared only)
  set(AURORA_SDL3_LINKAGE shared CACHE STRING "")
endif ()

# ── Dawn trimming ─────────────────────────────────────────────────────────────
# protobuf is only used by Tint's IR binary format (fuzzers/tools). When
# cross-compiling it would also require a host protoc.
set(DAWN_BUILD_PROTOBUF OFF CACHE BOOL "")
set(TINT_BUILD_IR_BINARY OFF CACHE BOOL "")
# The GL/GLES backends are not needed: Vulkan (Linux) and D3D12/D3D11 (Windows)
# cover every target. Saves build time.
set(DAWN_ENABLE_DESKTOP_GL OFF CACHE BOOL "")
set(DAWN_ENABLE_OPENGLES OFF CACHE BOOL "")

# ── SQLite (aurora's pipeline/Dawn cache) ─────────────────────────────────────
# Arch's lib32-sqlite ships libsqlite3.so without a SONAME, so linking it would
# record the absolute path /usr/lib32/libsqlite3.so as NEEDED. Build the
# amalgamation statically instead (same archive aurora would fetch) and expose
# it as SQLite3::SQLite3, which aurora's extern/CMakeLists.txt picks up first.
if (NOT TARGET SQLite3::SQLite3)
  include(FetchContent)
  FetchContent_Declare(swv_sqlite3
    URL https://sqlite.org/2026/sqlite-amalgamation-3510300.zip
    URL_HASH SHA256=acb1e6f5d832484bf6d32b681e858c38add8b2acdfd42ac5df24b8afb46552b4
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
  )
  FetchContent_MakeAvailable(swv_sqlite3)
  add_library(swv_sqlite3 STATIC "${swv_sqlite3_SOURCE_DIR}/sqlite3.c")
  target_include_directories(swv_sqlite3 PUBLIC "${swv_sqlite3_SOURCE_DIR}")
  set_target_properties(swv_sqlite3 PROPERTIES POSITION_INDEPENDENT_CODE ON)
  find_package(Threads REQUIRED)
  target_link_libraries(swv_sqlite3 PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
  add_library(SQLite3::SQLite3 INTERFACE IMPORTED GLOBAL)
  target_link_libraries(SQLite3::SQLite3 INTERFACE swv_sqlite3)
endif ()
set(CMAKE_DISABLE_FIND_PACKAGE_SQLite3 ON)

# ── Patches ───────────────────────────────────────────────────────────────────
# aurora is a submodule; patch it in place, idempotently (git apply --check
# --reverse tells us whether a patch is already applied).
find_package(Git REQUIRED)
function(swv_apply_patch repo_dir patch)
  execute_process(COMMAND "${GIT_EXECUTABLE}" apply --check --reverse "${patch}"
                  WORKING_DIRECTORY "${repo_dir}" RESULT_VARIABLE _already OUTPUT_QUIET ERROR_QUIET)
  if (_already EQUAL 0)
    return()
  endif ()
  execute_process(COMMAND "${GIT_EXECUTABLE}" apply "${patch}"
                  WORKING_DIRECTORY "${repo_dir}" RESULT_VARIABLE _res ERROR_VARIABLE _err)
  if (NOT _res EQUAL 0)
    message(FATAL_ERROR "Failed to apply ${patch} in ${repo_dir}:\n${_err}")
  endif ()
  message(STATUS "swv: applied ${patch}")
endfunction()

file(GLOB SWV_AURORA_PATCHES "${SWV_PATCH_DIR}/aurora-*.patch")
list(SORT SWV_AURORA_PATCHES)
foreach (_p IN LISTS SWV_AURORA_PATCHES)
  swv_apply_patch("${SWV_AURORA_DIR}" "${_p}")
endforeach ()

# Pipeline cache stamp (docs/gfx_bridge.md, "Pipelines and caches"): names the layout of aurora's pipeline
# configurations in this build, from the (patched) headers that define them. The per-user pipeline_cache.db is
# emptied and the bundled pre-warm list (data/pipelines/pipelines.txt -> initial_pipeline_cache.db) is ignored
# when their stamp differs. Written to <build>/pso_stamp.txt for tools/pso_list.py.
set(_swv_pso_files lib/gx/pipeline.hpp lib/gx/gx.hpp lib/gfx/clear.hpp)
set(_swv_pso_cat "")
foreach (_f IN LISTS _swv_pso_files)
  file(SHA256 "${SWV_AURORA_DIR}/${_f}" _h)
  string(APPEND _swv_pso_cat "${_h}\n")
  set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SWV_AURORA_DIR}/${_f}")
endforeach ()
string(SHA256 _swv_pso_h "${_swv_pso_cat}")
string(SUBSTRING "${_swv_pso_h}" 0 16 _swv_pso_h)
file(STRINGS "${SWV_AURORA_DIR}/lib/gx/pipeline.hpp" _swv_pso_v REGEX "GXPipelineConfigVersion = [0-9]+")
string(REGEX REPLACE ".*= ([0-9]+).*" "\\1" _swv_pso_v "${_swv_pso_v}")
set(SWV_PSO_STAMP "gx${_swv_pso_v}-${_swv_pso_h}" CACHE INTERNAL "pipeline cache stamp")
set(_swv_pso_old "")
if (EXISTS "${CMAKE_BINARY_DIR}/pso_stamp.txt")
  file(READ "${CMAKE_BINARY_DIR}/pso_stamp.txt" _swv_pso_old)
endif ()
if (NOT _swv_pso_old STREQUAL "${SWV_PSO_STAMP}\n")
  file(WRITE "${CMAKE_BINARY_DIR}/pso_stamp.txt" "${SWV_PSO_STAMP}\n")
endif ()
message(STATUS "swv: pipeline cache stamp ${SWV_PSO_STAMP}")

# Dawn is fetched by aurora with FetchContent. Declaring it first here wins
# (first declaration of a name is the one used), which lets us add a
# PATCH_COMMAND. Keep URL/ref in sync with aurora's AuroraDependencyVersions.
include("${SWV_AURORA_DIR}/cmake/AuroraDependencyVersions.cmake")
file(GLOB SWV_DAWN_PATCHES "${SWV_PATCH_DIR}/dawn-*.patch")
list(SORT SWV_DAWN_PATCHES)
if (SWV_DAWN_PATCHES)
  string(REPLACE ";" "|" _swv_dawn_patch_arg "${SWV_DAWN_PATCHES}")
  include(FetchContent)
  FetchContent_Declare(dawn
    URL "https://github.com/encounter/dawn/archive/${AURORA_DAWN_REF}.tar.gz"
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
    EXCLUDE_FROM_ALL
    PATCH_COMMAND "${CMAKE_COMMAND}" "-DPATCHES=${_swv_dawn_patch_arg}"
                  -P "${SWV_PATCH_DIR}/apply_patches.cmake"
  )
endif ()

add_subdirectory("${SWV_AURORA_DIR}" "${CMAKE_BINARY_DIR}/aurora" EXCLUDE_FROM_ALL)
