# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor bus in here, so the unit tests need none.
add_library(clipboard_logic STATIC src/history.cpp)
target_include_directories(clipboard_logic PUBLIC src)
target_link_libraries(clipboard_logic PUBLIC nde_options PkgConfig::XCB)

pkg_check_modules(XFIXES REQUIRED IMPORTED_TARGET xcb-xfixes)
add_executable(nexo-clipboard src/main.cpp src/keeper.cpp src/history_bus.cpp src/chooser.cpp)
target_link_libraries(nexo-clipboard PRIVATE clipboard_logic nde_ui PkgConfig::XFIXES)
target_compile_definitions(nexo-clipboard PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-clipboard)
nde_precompile(std clipboard_logic)

nde_precompile(toolkit nexo-clipboard)

if(BUILD_TESTING)
  add_executable(clipboard-unit-tests tests/unit_tests.cpp)
  target_link_libraries(clipboard-unit-tests PRIVATE clipboard_logic)
  nde_precompile(std clipboard-unit-tests)
  add_test(NAME clipboard-unit COMMAND clipboard-unit-tests)
endif()
