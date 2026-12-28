# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
add_executable(core-tests core_tests.cpp)
target_link_libraries(core-tests PRIVATE nexo_files_core)
add_test(NAME core COMMAND core-tests)

# With an X server, a bus and services of their own, from the tests of NDE.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(NEXOWM "${CMAKE_SOURCE_DIR}/../NexoWindowManager-X11/build/default/nexowm"
  CACHE FILEPATH "The window manager to test with")
add_test(NAME file-manager
  COMMAND ${Python3_EXECUTABLE} -m pytest -q -n 4 -p no:cacheprovider ${CMAKE_CURRENT_SOURCE_DIR}/test_files.py)
set_tests_properties(file-manager PROPERTIES TIMEOUT 180 ENVIRONMENT
  "NEXO_FILES=$<TARGET_FILE:nexo-files>;NDE_TESTS=${NDE_DIR}/tests;NEXOWM=${NEXOWM};PYTHONDONTWRITEBYTECODE=1")
