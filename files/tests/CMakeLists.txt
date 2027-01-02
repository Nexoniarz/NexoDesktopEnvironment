# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

add_executable(core-tests core_tests.cpp)
target_link_libraries(core-tests PRIVATE nexo_files_core)
nde_precompile(std core-tests)
add_test(NAME files-core COMMAND core-tests)
nde_program_test(files test_files.py)
