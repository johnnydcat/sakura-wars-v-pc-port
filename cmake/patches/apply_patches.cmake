# cmake -DPATCHES="a.patch|b.patch" -P apply_patches.cmake
# Runs in the source dir being patched (FetchContent PATCH_COMMAND), applying
# each patch idempotently.
#
# The FetchContent source dir lives inside the port's own git work tree
# (build-*/_deps/...). Plain `git apply` would then treat paths as relative to
# the port repo root and silently skip every hunk, so stop git's repository
# discovery at the parent of the source dir.
string(REPLACE "|" ";" _patches "${PATCHES}")
find_package(Git REQUIRED)
get_filename_component(_src "${CMAKE_CURRENT_BINARY_DIR}" ABSOLUTE)
get_filename_component(_parent "${_src}" DIRECTORY)
set(ENV{GIT_CEILING_DIRECTORIES} "${_parent}")
foreach (_p IN LISTS _patches)
  execute_process(COMMAND "${GIT_EXECUTABLE}" apply --check --reverse "${_p}"
                  WORKING_DIRECTORY "${_src}" RESULT_VARIABLE _already OUTPUT_QUIET ERROR_QUIET)
  if (_already EQUAL 0)
    message(STATUS "already applied: ${_p}")
    continue()
  endif ()
  execute_process(COMMAND "${GIT_EXECUTABLE}" apply "${_p}"
                  WORKING_DIRECTORY "${_src}" RESULT_VARIABLE _res ERROR_VARIABLE _err)
  if (NOT _res EQUAL 0)
    message(FATAL_ERROR "Failed to apply ${_p}: ${_err}")
  endif ()
  message(STATUS "applied ${_p}")
endforeach ()
