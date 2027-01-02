# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor toolkit in here, so the unit tests need none.
add_library(screenshot_logic STATIC src/shot.cpp src/selection.cpp src/effects.cpp src/drawing.cpp)
target_include_directories(screenshot_logic PUBLIC src)

pkg_check_modules(XTEST REQUIRED IMPORTED_TARGET xcb-xtest)
add_executable(nexo-screenshot src/main.cpp src/grab.cpp src/area.cpp src/clipboard.cpp src/output.cpp src/notice.cpp
  src/canvas.cpp src/editor.cpp src/tools.cpp)
target_link_libraries(nexo-screenshot PRIVATE screenshot_logic nexo_pictures nde_ui PkgConfig::XTEST)
target_compile_definitions(nexo-screenshot PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-screenshot)
install(FILES data/org.nexodesktop.Screenshot.desktop data/org.nexodesktop.PictureEditor.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
nde_precompile(toolkit nexo-screenshot)

if(BUILD_TESTING)
  add_executable(screenshot-unit-tests tests/unit_tests.cpp)
  target_link_libraries(screenshot-unit-tests PRIVATE screenshot_logic)
  add_test(NAME screenshot-unit COMMAND screenshot-unit-tests)
endif()
