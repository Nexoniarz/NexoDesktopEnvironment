# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

add_executable(settings-unit-tests unit_tests.cpp)
target_link_libraries(settings-unit-tests PRIVATE settings_answers)
add_test(NAME settings-unit COMMAND settings-unit-tests)

# With an X server, a bus and services of their own, from the tests of NDE.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(NEXOWM "${CMAKE_SOURCE_DIR}/../NexoWindowManager-X11/build/default/nexowm"
  CACHE FILEPATH "The window manager to test with")
set(NEXO_SETTINGSD "${NDE_DIR}/build/default/settings/nexo-settingsd"
  CACHE FILEPATH "The settings service to test with")
add_test(NAME settings-program
  COMMAND ${Python3_EXECUTABLE} -m pytest -q -n 4 -p no:cacheprovider
    ${CMAKE_CURRENT_SOURCE_DIR}/test_settings.py)
set_tests_properties(settings-program PROPERTIES TIMEOUT 180 ENVIRONMENT
  "NEXO_SETTINGS=$<TARGET_FILE:nexo-settings>;NDE_TESTS=${NDE_DIR}/tests;NEXO_SETTINGSD=${NEXO_SETTINGSD};NEXOWM=${NEXOWM};PYTHONDONTWRITEBYTECODE=1")
