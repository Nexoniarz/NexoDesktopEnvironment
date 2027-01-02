# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# What makes building faster and changes nothing in the programs. All of it is
# used only where it is there.
option(NDE_PRECOMPILE "Read the headers that nearly every file has only once" ON)

find_program(CCACHE ccache)
if(CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  # With precompiled headers ccache wants to be told that it may trust them.
  set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env CCACHE_SLOPPINESS=pch_defines,time_macros ${CCACHE})
endif()

include(CheckLinkerFlag)
check_linker_flag(CXX -fuse-ld=mold NDE_HAS_MOLD)
if(NDE_HAS_MOLD)
  add_link_options(-fuse-ld=mold)
endif()

# The targets get the headers of `kind`: std or toolkit.
function(nde_precompile kind)
  if(NDE_PRECOMPILE)
    foreach(target IN LISTS ARGN)
      target_precompile_headers(${target} REUSE_FROM nde_headers_${kind})
    endforeach()
  endif()
endfunction()

function(nde_make_precompiled_headers)
  if(NOT NDE_PRECOMPILE)
    return()
  endif()
  set(std <algorithm> <array> <cerrno> <charconv> <chrono> <cmath> <cstdint> <cstdio> <cstdlib> <cstring> <ctime>
    <filesystem> <fstream> <functional> <iterator> <map> <memory> <optional> <set> <sstream> <stdexcept> <string>
    <string_view> <system_error> <thread> <utility> <vector>)
  file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/precompiled.cpp CONTENT "// Only for the precompiled headers.\n")
  add_library(nde_headers_std OBJECT ${CMAKE_BINARY_DIR}/precompiled.cpp)
  target_link_libraries(nde_headers_std PRIVATE nde_options)
  target_precompile_headers(nde_headers_std PRIVATE ${std})
  add_library(nde_headers_toolkit OBJECT ${CMAKE_BINARY_DIR}/precompiled.cpp)
  target_link_libraries(nde_headers_toolkit PRIVATE nde_options ntk::ntk)
  # Not NTK/platform.H: Xlib's macros, such as None, are not for every file.
  target_precompile_headers(nde_headers_toolkit PRIVATE ${std} <NTK/Ntk.H> <NTK/N_Relief.H> <NTK/N_Theme.H>
    <NTK/N_Box.H> <NTK/N_Button.H> <NTK/N_Double_Window.H> <NTK/N_Input.H> <NTK/N_RGB_Image.H> <NTK/n_ask.H> <NTK/n_draw.H>)
endfunction()
