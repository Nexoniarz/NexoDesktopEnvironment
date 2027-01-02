# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
add_executable(notify-unit-tests unit_tests.cpp)
target_link_libraries(notify-unit-tests PRIVATE notify_logic)
nde_precompile(std notify-unit-tests)
add_test(NAME notify-unit COMMAND notify-unit-tests)
