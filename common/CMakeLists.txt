# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# Configuration files; without the toolkit, for the unit tests.
add_library(nde_lines STATIC lines.cpp)
target_include_directories(nde_lines PUBLIC .)
target_link_libraries(nde_lines PUBLIC nde_options)

# The windows of other programs; without the toolkit too.
add_library(nde_x11 STATIC x11.cpp)
target_include_directories(nde_x11 PUBLIC .)
target_link_libraries(nde_x11 PUBLIC nde_options PkgConfig::XCB)

# The installed programs, types of files, names of colours.
add_library(nde_programs STATIC apps.cpp launch.cpp mime.cpp colours.cpp file_work.cpp)
target_link_libraries(nde_programs PUBLIC nde_lines)

# What several programs of the desktop need.
add_library(nde_common STATIC dbus.cpp objects.cpp settings_client.cpp quit_signals.cpp look.cpp)
target_link_libraries(nde_common PUBLIC nde_lines nde_x11 PkgConfig::DBUS ntk::ntk Intl::Intl)

# What they show in the same way.
add_library(nde_ui STATIC icons.cpp menus.cpp backdrop.cpp text.cpp style_picker.cpp
  wallpaper.cpp picture_chooser.cpp)
target_link_libraries(nde_ui PUBLIC nde_common nde_programs ntk::images)

# Networks, Bluetooth and sound.
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse)
add_library(nde_devices STATIC network.cpp bluetooth.cpp sound.cpp device_lists.cpp
  batteries.cpp camera.cpp)
target_link_libraries(nde_devices PUBLIC nde_ui PRIVATE PkgConfig::PULSE)

if(BUILD_TESTING)
  add_executable(common-unit-tests tests/unit_tests.cpp)
  target_link_libraries(common-unit-tests PRIVATE nde_programs)
  add_test(NAME common-unit COMMAND common-unit-tests)
endif()
