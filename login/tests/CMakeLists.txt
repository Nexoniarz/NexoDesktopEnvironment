# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

add_executable(login-unit-tests unit_tests.cpp)
target_link_libraries(login-unit-tests PRIVATE nexo_login_daemon nexo_login_view)
nde_precompile(toolkit login-unit-tests)
add_test(NAME login-unit COMMAND login-unit-tests)

# With users, passwords and PAM's rules of their own, in namespaces.
foreach(name login lock)
  add_test(NAME ${name} COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/run-isolated.sh
    ${Python3_EXECUTABLE} -m pytest -q -rsfE --tb=short -p no:cacheprovider ${CMAKE_CURRENT_SOURCE_DIR}/test_${name}.py)
  set_tests_properties(${name} PROPERTIES TIMEOUT 400 SKIP_RETURN_CODE 77 ENVIRONMENT
    "${nde_test_environment};NEXO_LOGIN_BUILD=${CMAKE_CURRENT_BINARY_DIR}/..")
endforeach()
