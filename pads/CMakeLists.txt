# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor devices in here, so the unit tests need none.
add_library(pads_logic STATIC src/pad.cpp src/pad_settings.cpp src/pad_control.cpp)
target_include_directories(pads_logic PUBLIC src)
target_link_libraries(pads_logic PUBLIC nde_ui)

# Controllers through evdev, which Linux and FreeBSD have; without it there are none.
include(CheckIncludeFileCXX)
check_include_file_cxx(linux/input.h NDE_HAS_LINUX_INPUT_H)
add_library(nde_pads STATIC src/pad_devices.cpp src/pad_words.cpp src/key_codes.cpp)
target_link_libraries(nde_pads PUBLIC pads_logic nde_ui)
if(UDEV_FOUND AND NDE_HAS_LINUX_INPUT_H)
  target_link_libraries(nde_pads PRIVATE PkgConfig::UDEV)
  target_compile_definitions(nde_pads PRIVATE NDE_HAS_EVDEV)
endif()

pkg_check_modules(XTEST REQUIRED IMPORTED_TARGET xcb-xtest)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)
add_executable(nexo-pads src/main.cpp src/fake_input.cpp src/screen_keyboard.cpp)
target_link_libraries(nexo-pads PRIVATE nde_pads PkgConfig::XTEST PkgConfig::XKBCOMMON X11::X11)
target_compile_definitions(nexo-pads PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-pads)
install(FILES data/org.nexodesktop.Keyboard.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

nde_precompile(toolkit pads_logic nde_pads nexo-pads)

if(BUILD_TESTING)
  add_executable(pads-unit-tests tests/unit_tests.cpp)
  target_link_libraries(pads-unit-tests PRIVATE pads_logic)
  nde_precompile(toolkit pads-unit-tests)
  add_test(NAME pads-unit COMMAND pads-unit-tests)
endif()
