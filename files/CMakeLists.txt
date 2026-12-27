# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
cmake_minimum_required(VERSION 3.25)
project(nexo-files VERSION 26.12.01 LANGUAGES C CXX)
set(NEXO_FILES_VERSION "26.12.01")  # CMake drops the leading zero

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

# The work with files, without windows, for the unit tests.
add_library(nexo_files_core STATIC src/listing.cpp src/work.cpp src/addresses.cpp
  src/actions.cpp src/options.cpp src/discovery.cpp)
target_include_directories(nexo_files_core PUBLIC src)
target_link_libraries(nexo_files_core PUBLIC nde_programs Threads::Threads)

add_executable(nexo-files src/main.cpp src/shared.cpp src/window.cpp src/window_files.cpp src/file_view.cpp src/path_bar.cpp
  src/properties.cpp src/clipboard.cpp src/thumbnails.cpp src/jobs.cpp
  src/command.cpp src/connection.cpp src/network_dialogs.cpp src/preferences.cpp src/service.cpp)
target_link_libraries(nexo-files PRIVATE nexo_files_core nde_devices nde_system)
target_compile_definitions(nexo-files PRIVATE
  NDE_TEXT_DOMAIN="nexo-files" NEXO_FILES_VERSION="${NEXO_FILES_VERSION}" NEXO_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-files)
# The taskbar and the desktop look for it by this name.
install(FILES data/org.nexodesktop.Files.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
add_subdirectory(po)
