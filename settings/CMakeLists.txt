# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
cmake_minimum_required(VERSION 3.25)
project(nexo-settings VERSION 26.12.01 LANGUAGES C CXX)
set(NEXO_SETTINGS_VERSION "26.12.01")  # CMake drops the leading zero

option(NEXO_WERROR "Treat warnings as errors" ON)
option(NEXO_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
set(NDE_DIR "${CMAKE_SOURCE_DIR}/../NexoDesktopEnvironment" CACHE PATH
  "The source of the Nexo Desktop Environment, for what the programs share")
if(NOT EXISTS "${NDE_DIR}/common/CMakeLists.txt")
  message(FATAL_ERROR "NDE_DIR (${NDE_DIR}) has no source of the Nexo Desktop Environment")
endif()

# For the page about the desktop.
file(STRINGS "${NDE_DIR}/CMakeLists.txt" nde_version REGEX "^set\\(NDE_VERSION ")
if(NOT nde_version MATCHES "\"([0-9.]+)\"")
  message(FATAL_ERROR "${NDE_DIR}/CMakeLists.txt doesn't say its NDE_VERSION")
endif()
set(NDE_VERSION "${CMAKE_MATCH_1}")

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

# Without the toolkit, for the unit tests.
add_library(settings_answers STATIC src/answers.cpp)
target_include_directories(settings_answers PUBLIC src)
target_link_libraries(settings_answers PUBLIC nde_options)

add_executable(nexo-settings src/main.cpp src/window.cpp src/pages.cpp src/appearance_page.cpp src/background_page.cpp
  src/computer_pages.cpp src/shortcuts_page.cpp
  src/hardware_pages.cpp src/system_pages.cpp src/device_pages.cpp src/network_page.cpp src/network_dialogs.cpp src/taskbar_pages.cpp
  src/about_page.cpp src/display_map.cpp)
target_link_libraries(nexo-settings PRIVATE settings_answers nde_devices nde_displays nde_programs nde_weather nde_system)
target_compile_definitions(nexo-settings PRIVATE
  NDE_TEXT_DOMAIN="nexo-settings" NEXO_SETTINGS_VERSION="${NEXO_SETTINGS_VERSION}"
  NDE_VERSION="${NDE_VERSION}"
  NEXO_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-settings)
# The taskbar and the desktop look for it by this name.
install(FILES data/org.nexodesktop.Settings.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
add_subdirectory(po)
