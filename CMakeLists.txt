# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
cmake_minimum_required(VERSION 3.25)
project(nde VERSION 27.01.01 LANGUAGES C CXX)
set(NDE_VERSION "27.01.01")  # CMake drops the leading zero

option(NDE_WERROR "Treat warnings as errors" ON)
option(NDE_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(cmake/FastBuild.cmake)
# Installed programs find libraries that are in unusual places, as with Nix.
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)
find_package(PkgConfig REQUIRED)
find_package(Intl REQUIRED)
find_package(Threads REQUIRED)
find_package(X11 REQUIRED)
# An installed NTK, or its build tree.
find_package(NTK REQUIRED CONFIG HINTS ${CMAKE_SOURCE_DIR}/../../novatoolkit/build)
pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)

add_library(nde_options INTERFACE)
target_compile_options(nde_options INTERFACE
  -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 $<$<BOOL:${NDE_WERROR}>:-Werror>)
# Every program has threads, in NTK or of its own. PulseAudio says so in this way, and
# precompiled headers have to be made with the same words as the files that use them.
target_compile_definitions(nde_options INTERFACE _REENTRANT)
if(NDE_SANITIZE)
  target_compile_options(nde_options INTERFACE
    -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  target_link_options(nde_options INTERFACE -fsanitize=address,undefined)
endif()

nde_make_precompiled_headers()

include(CTest)
include(cmake/Translations.cmake)
if(BUILD_TESTING)
  include(cmake/ProgramTests.cmake)
endif()

add_subdirectory(common)
# The desktop
foreach(part wm notifications settingsd clipboard polkit portal pads taskbar desktop screenshot viewer session screensaver login)
  add_subdirectory(${part})
endforeach()
# Its programs
foreach(part settings files terminal monitor calculator)
  add_subdirectory(${part})
endforeach()
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
nde_translations(nde
  notifications/src/main.cpp notifications/src/popup.cpp settingsd/src/main.cpp clipboard/src/main.cpp clipboard/src/chooser.cpp polkit/src/main.cpp polkit/src/question.cpp portal/src/main.cpp desktop/src/main.cpp
  desktop/src/screen.cpp session/src/main.cpp session/src/rescue.cpp taskbar/src/main.cpp taskbar/src/bar.cpp
  taskbar/src/bar_buttons.cpp common/menus.cpp taskbar/src/weather_view.cpp taskbar/src/music_view.cpp taskbar/src/desks.cpp taskbar/src/store_window.cpp taskbar/src/start_finding.cpp common/weather.cpp
  taskbar/src/start_screen.cpp taskbar/src/start_editing.cpp taskbar/src/start_groups.cpp common/style_picker.cpp common/ask_for_files.cpp common/theme_import.cpp common/style_files.cpp
  screensaver/src/main.cpp screensaver/src/scenes.cpp
  screenshot/src/main.cpp screenshot/src/area.cpp screenshot/src/editor.cpp screenshot/src/tools.cpp screenshot/src/output.cpp screenshot/src/notice.cpp common/device_lists.cpp common/power.cpp
  common/run_app.cpp common/open_with.cpp common/keep_appimage.cpp common/drives.cpp common/open_drive.cpp common/drive_info.cpp taskbar/src/previews.cpp taskbar/src/quick_panel.cpp taskbar/src/tray.cpp taskbar/src/osd.cpp taskbar/src/changes.cpp taskbar/src/usb_watch.cpp
  taskbar/src/battery_alert.cpp taskbar/src/bluetooth_watch.cpp taskbar/src/clock_panel.cpp common/batteries.cpp common/session_part.cpp common/tabs.cpp common/options_window.cpp
  pads/src/main.cpp pads/src/pad.cpp pads/src/pad_settings.cpp pads/src/screen_keyboard.cpp
  common/form.cpp common/program_editor.cpp viewer/src/main.cpp viewer/src/window.cpp viewer/src/gallery.cpp
  monitor/src/main.cpp monitor/src/window.cpp monitor/src/performance.cpp
  calculator/src/main.cpp calculator/src/window.cpp calculator/src/parts.cpp calculator/src/calculator_page.cpp
  calculator/src/programmer_page.cpp calculator/src/graph_page.cpp calculator/src/units_page.cpp calculator/src/units.cpp)
