# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
add_executable(notify-unit-tests unit_tests.cpp)
target_link_libraries(notify-unit-tests PRIVATE notify_logic)
add_test(NAME notify-unit COMMAND notify-unit-tests)

# With an X server and a bus of their own; the session in use isn't touched.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(NEXOWM "${CMAKE_SOURCE_DIR}/../NexoWindowManager-X11/build/default/nexowm"
  CACHE FILEPATH "The window manager to test with")
add_test(NAME notify-popups
  COMMAND ${Python3_EXECUTABLE} -m pytest -q -n 4 -p no:cacheprovider
    ${CMAKE_CURRENT_SOURCE_DIR}/test_popups.py)
set_tests_properties(notify-popups PROPERTIES TIMEOUT 120 ENVIRONMENT
  "NEXO_NOTIFY=$<TARGET_FILE:nexo-notify>;NEXOWM=${NEXOWM};PYTHONDONTWRITEBYTECODE=1")
