# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# libmpdec: every system with Python has it. Older versions come without a file for pkg-config.
pkg_check_modules(MPDEC IMPORTED_TARGET libmpdec)
if(NOT MPDEC_FOUND)
  find_path(MPDEC_INCLUDE mpdecimal.h REQUIRED)
  find_library(MPDEC_LIBRARY mpdec REQUIRED)
  add_library(PkgConfig::MPDEC INTERFACE IMPORTED)
  target_include_directories(PkgConfig::MPDEC INTERFACE ${MPDEC_INCLUDE})
  target_link_libraries(PkgConfig::MPDEC INTERFACE ${MPDEC_LIBRARY})
endif()

# Neither display nor toolkit in here, so the unit tests need none.
add_library(calculator_logic STATIC src/real.cpp src/functions.cpp src/expression.cpp src/bits.cpp src/units.cpp)
target_include_directories(calculator_logic PUBLIC src)
target_link_libraries(calculator_logic PUBLIC nde_options PkgConfig::MPDEC)
nde_precompile(std calculator_logic)

add_executable(nexo-calculator src/main.cpp src/window.cpp src/parts.cpp src/calculator_page.cpp src/programmer_page.cpp
  src/graph_page.cpp src/units_page.cpp)
target_link_libraries(nexo-calculator PRIVATE calculator_logic nde_ui)
target_compile_definitions(nexo-calculator PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-calculator)
install(FILES data/org.nexodesktop.Calculator.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
nde_precompile(toolkit nexo-calculator)

if(BUILD_TESTING)
  add_executable(calculator-unit-tests tests/unit_tests.cpp)
  target_link_libraries(calculator-unit-tests PRIVATE calculator_logic)
  nde_precompile(std calculator-unit-tests)
  add_test(NAME calculator-unit COMMAND calculator-unit-tests)
endif()
