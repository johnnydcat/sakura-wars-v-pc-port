# Each platform layer adds itself here.
foreach(_sub cri rvl compat snd gfx)
  if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sub}/CMakeLists.txt")
    add_subdirectory(${_sub})
  endif()
endforeach()
