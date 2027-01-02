# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

add_executable(settings-unit-tests unit_tests.cpp)
target_link_libraries(settings-unit-tests PRIVATE settings_answers)
nde_precompile(std settings-unit-tests)
add_test(NAME settings-unit COMMAND settings-unit-tests)
nde_program_test(settings-program test_settings.py)
nde_program_test(settings-accounts test_accounts.py)
