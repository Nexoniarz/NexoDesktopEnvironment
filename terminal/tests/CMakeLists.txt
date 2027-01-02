# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

add_executable(vt-tests vt_tests.cpp)
target_link_libraries(vt-tests PRIVATE nexo_vt)
nde_precompile(std vt-tests)
add_test(NAME terminal-vt COMMAND vt-tests)
add_executable(parts-tests parts_tests.cpp ../src/options.cpp)
target_link_libraries(parts-tests PRIVATE nexo_vt nde_lines)
nde_precompile(std parts-tests)
add_test(NAME terminal-parts COMMAND parts-tests)
add_executable(vt-speed EXCLUDE_FROM_ALL vt_speed.cpp)  # to measure, not to test
target_link_libraries(vt-speed PRIVATE nexo_vt)
nde_program_test(terminal test_terminal.py)

# Runs a program in the terminal without a window, for esctest; see README.md.
add_executable(vt-host EXCLUDE_FROM_ALL vt_host.cpp ../src/child.cpp)
target_link_libraries(vt-host PRIVATE nexo_vt Threads::Threads $<$<BOOL:${UTIL_LIBRARY}>:${UTIL_LIBRARY}>)
