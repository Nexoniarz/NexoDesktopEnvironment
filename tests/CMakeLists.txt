# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# With an X server and a bus of their own; the session in use isn't touched.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(NEXOWM "${CMAKE_SOURCE_DIR}/../NexoWindowManager-X11/build/default/nexowm"
  CACHE FILEPATH "The window manager to test with")
cmake_path(REPLACE_FILENAME NEXOWM nexo-compositor OUTPUT_VARIABLE NEXO_COMPOSITOR)
foreach(name IN ITEMS popups taskbar taskbar_place weather settings quick desktop session)
  add_test(NAME ${name}
    COMMAND ${Python3_EXECUTABLE} -m pytest -q -n 4 -p no:cacheprovider
      ${CMAKE_CURRENT_SOURCE_DIR}/test_${name}.py)
  set_tests_properties(${name} PROPERTIES TIMEOUT 120 ENVIRONMENT
    "NEXO_NOTIFY=$<TARGET_FILE:nexo-notify>;NEXO_DESKTOP=$<TARGET_FILE:nexo-desktop>;NEXO_SCREENSHOT=$<TARGET_FILE:nexo-screenshot>;NEXO_SESSION=$<TARGET_FILE:nexo-session>;NEXO_SETTINGSD=$<TARGET_FILE:nexo-settingsd>;NEXO_TASKBAR=$<TARGET_FILE:nexo-taskbar>;NEXOWM=${NEXOWM};NEXO_COMPOSITOR=${NEXO_COMPOSITOR};PYTHONDONTWRITEBYTECODE=1")
endforeach()
