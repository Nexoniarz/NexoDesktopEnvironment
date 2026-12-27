# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
add_executable(vt-tests vt_tests.cpp)
target_link_libraries(vt-tests PRIVATE nexo_vt)
add_test(NAME vt COMMAND vt-tests)
add_executable(vt-speed EXCLUDE_FROM_ALL vt_speed.cpp)  # to measure, not to test
target_link_libraries(vt-speed PRIVATE nexo_vt)

# With an X server, a bus and a window manager of their own, from the tests of NDE.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(NEXOWM "${CMAKE_SOURCE_DIR}/../NexoWindowManager-X11/build/default/nexowm"
  CACHE FILEPATH "The window manager to test with")
set(NEXO_SETTINGSD "${NDE_DIR}/build/default/settings/nexo-settingsd"
  CACHE FILEPATH "The settings service to test with")
add_test(NAME terminal-window
  COMMAND ${Python3_EXECUTABLE} -m pytest -q -n 2 -p no:cacheprovider
    ${CMAKE_CURRENT_SOURCE_DIR}/test_terminal.py)
set_tests_properties(terminal-window PROPERTIES TIMEOUT 120 ENVIRONMENT
  "NEXO_TERMINAL=$<TARGET_FILE:nexo-terminal>;NDE_TESTS=${NDE_DIR}/tests;NEXO_SETTINGSD=${NEXO_SETTINGSD};NEXOWM=${NEXOWM};PYTHONDONTWRITEBYTECODE=1")

# Runs a program in the terminal without a window, for esctest; see README.md.
add_executable(vt-host EXCLUDE_FROM_ALL vt_host.cpp ${CMAKE_SOURCE_DIR}/src/child.cpp)
target_link_libraries(vt-host PRIVATE nexo_vt Threads::Threads $<$<BOOL:${UTIL_LIBRARY}>:${UTIL_LIBRARY}>)
