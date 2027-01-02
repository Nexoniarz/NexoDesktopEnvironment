# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Without the toolkit, for the unit tests and for nexo-settingsd.
add_library(saver_list STATIC src/saver_list.cpp)
target_include_directories(saver_list PUBLIC src)
target_link_libraries(saver_list PUBLIC nde_programs)

# For the program, the locked screen, and small pictures in the settings.
add_library(nde_savers STATIC src/savers.cpp src/scenes.cpp)
target_link_libraries(nde_savers PUBLIC saver_list nde_ui X11::X11)

add_executable(nexo-screensaver src/main.cpp)
target_link_libraries(nexo-screensaver PRIVATE nde_savers)
target_compile_definitions(nexo-screensaver PRIVATE NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-screensaver)

nde_precompile(std saver_list)
nde_precompile(toolkit nde_savers nexo-screensaver)

if(BUILD_TESTING)
  add_executable(screensaver-unit-tests tests/unit_tests.cpp)
  target_link_libraries(screensaver-unit-tests PRIVATE saver_list)
  nde_precompile(std screensaver-unit-tests)
  add_test(NAME screensaver-unit COMMAND screensaver-unit-tests)
endif()
