# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
cmake_minimum_required(VERSION 3.25)
project(nde VERSION 26.12.01 LANGUAGES C CXX)
set(NDE_VERSION "26.12.01")  # CMake drops the leading zero

option(NDE_WERROR "Treat warnings as errors" ON)
option(NDE_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
# Installed programs find libraries that are in unusual places, as with Nix.
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)
find_package(PkgConfig REQUIRED)
find_package(Intl REQUIRED)
# An installed NTK, or its build tree next to NDE.
find_package(NTK REQUIRED CONFIG HINTS ${CMAKE_SOURCE_DIR}/../../novatoolkit/build)
pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)

add_library(nde_options INTERFACE)
target_compile_options(nde_options INTERFACE
  -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 $<$<BOOL:${NDE_WERROR}>:-Werror>)
if(NDE_SANITIZE)
  target_compile_options(nde_options INTERFACE
    -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  target_link_options(nde_options INTERFACE -fsanitize=address,undefined)
endif()

include(CTest)
add_subdirectory(common)
add_subdirectory(notifications)
add_subdirectory(settingsd)
add_subdirectory(taskbar)
add_subdirectory(desktop)
add_subdirectory(screenshot)
add_subdirectory(session)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
add_subdirectory(po)
