# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
cmake_minimum_required(VERSION 3.25)
project(nexo-terminal VERSION 26.12.01 LANGUAGES C CXX)
set(NEXO_TERMINAL_VERSION "26.12.01")  # CMake drops the leading zero

option(NEXO_WERROR "Treat warnings as errors" ON)
option(NEXO_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
set(NDE_DIR "${CMAKE_SOURCE_DIR}/../NexoDesktopEnvironment" CACHE PATH
  "The source of the Nexo Desktop Environment, for what the programs share")
if(NOT EXISTS "${NDE_DIR}/common/CMakeLists.txt")
  message(FATAL_ERROR "NDE_DIR (${NDE_DIR}) has no source of the Nexo Desktop Environment")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
# Installed programs find libraries that are in unusual places, as with Nix.
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)
find_package(PkgConfig REQUIRED)
find_package(Intl REQUIRED)
find_package(Threads REQUIRED)
# An installed NTK, or its build tree next to NDE.
find_package(NTK REQUIRED CONFIG HINTS ${CMAKE_SOURCE_DIR}/../../novatoolkit/build)
pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
pkg_check_modules(FONTS REQUIRED IMPORTED_TARGET freetype2 fontconfig harfbuzz)
pkg_check_modules(PICTURES REQUIRED IMPORTED_TARGET libpng zlib)
pkg_check_modules(EPOXY REQUIRED IMPORTED_TARGET epoxy)
find_library(UTIL_LIBRARY util)  # forkpty, where the C library hasn't it

# What the shared part expects from its project.
add_library(nde_options INTERFACE)
target_compile_options(nde_options INTERFACE
  -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 $<$<BOOL:${NEXO_WERROR}>:-Werror>)
if(NEXO_SANITIZE)
  target_compile_options(nde_options INTERFACE
    -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  target_link_options(nde_options INTERFACE -fsanitize=address,undefined)
endif()

include(CTest)
add_subdirectory(${NDE_DIR}/common nde-common)

# The terminal without a window: what programs write, and what is to be seen.
add_library(nexo_vt STATIC src/vt/cell.cpp src/vt/terminal.cpp src/vt/parser.cpp src/vt/reading.cpp
  src/vt/images.cpp src/vt/decoding.cpp src/actions.cpp src/splits.cpp src/keys.cpp)
target_include_directories(nexo_vt PUBLIC src)
target_compile_definitions(nexo_vt PUBLIC NEXO_TERMINAL_VERSION="${NEXO_TERMINAL_VERSION}")
target_link_libraries(nexo_vt PUBLIC nde_options PRIVATE PkgConfig::PICTURES)

add_executable(nexo-terminal src/main.cpp src/window.cpp src/screen.cpp src/split_view.cpp src/tabs.cpp src/search_bar.cpp src/picture_file.cpp
  src/preferences.cpp src/session.cpp src/child.cpp src/options.cpp src/colours.cpp src/font.cpp
  src/drawings.cpp src/picture.cpp src/gl_painter.cpp src/soft_painter.cpp)
target_link_libraries(nexo-terminal PRIVATE nexo_vt nde_ui ntk::gl PkgConfig::FONTS PkgConfig::EPOXY
  Threads::Threads $<$<BOOL:${UTIL_LIBRARY}>:${UTIL_LIBRARY}>)
target_compile_definitions(nexo-terminal PRIVATE
  NDE_TEXT_DOMAIN="nexo-terminal" NEXO_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-terminal)
# The taskbar and the desktop look for it by this name.
install(FILES data/org.nexodesktop.Terminal.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
add_subdirectory(po)
