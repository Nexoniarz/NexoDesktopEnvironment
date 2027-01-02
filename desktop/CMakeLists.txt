# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor toolkit in here, so the unit tests need none.
add_library(desktop_logic STATIC src/files.cpp src/places.cpp)
target_include_directories(desktop_logic PUBLIC src)
target_link_libraries(desktop_logic PUBLIC nde_programs)

add_executable(nexo-desktop src/main.cpp src/screen.cpp src/soft_text.cpp)
target_link_libraries(nexo-desktop PRIVATE desktop_logic nde_ui nde_displays)
target_compile_definitions(nexo-desktop PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-desktop)

nde_precompile(std desktop_logic)

nde_precompile(toolkit nexo-desktop)

if(BUILD_TESTING)
  add_executable(desktop-unit-tests tests/unit_tests.cpp)
  target_link_libraries(desktop-unit-tests PRIVATE desktop_logic)
  nde_precompile(std desktop-unit-tests)
  add_test(NAME desktop-unit COMMAND desktop-unit-tests)
endif()
