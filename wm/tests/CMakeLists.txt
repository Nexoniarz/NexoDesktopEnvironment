# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
add_executable(nexowm-unit-tests unit_tests.cpp)
target_link_libraries(nexowm-unit-tests PRIVATE nexowm_logic compositor_logic)
add_test(NAME unit COMMAND nexowm-unit-tests)

# These start an X server without a screen (Xvfb) and never touch the one in
# use. One ctest entry per file, so "ctest -j" runs them side by side.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
foreach(name windows input hostile server compositor)
  add_test(NAME ${name}
    COMMAND ${Python3_EXECUTABLE} -m pytest -q -n 4 -p no:cacheprovider
      ${CMAKE_CURRENT_SOURCE_DIR}/test_${name}.py)
  set_tests_properties(${name} PROPERTIES TIMEOUT 120
    ENVIRONMENT "NEXOWM=$<TARGET_FILE:nexowm>;NEXO_COMPOSITOR=$<TARGET_FILE:nexo-compositor>;PYTHONDONTWRITEBYTECODE=1")
endforeach()
