# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
add_executable(taskbar-unit-tests unit_tests.cpp)
target_link_libraries(taskbar-unit-tests PRIVATE taskbar_logic)
nde_precompile(std taskbar-unit-tests)
add_test(NAME taskbar-unit COMMAND taskbar-unit-tests)
