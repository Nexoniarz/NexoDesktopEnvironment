# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

add_executable(nexowm-unit-tests unit_tests.cpp)
target_link_libraries(nexowm-unit-tests PRIVATE nexowm_logic compositor_logic)
nde_precompile(std nexowm-unit-tests)
add_test(NAME wm-unit COMMAND nexowm-unit-tests)

foreach(name windows input hostile server compositor)
  nde_program_test(wm-${name} test_${name}.py)
endforeach()
