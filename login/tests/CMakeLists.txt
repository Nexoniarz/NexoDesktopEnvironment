# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
add_executable(login-unit-tests unit_tests.cpp)
target_link_libraries(login-unit-tests PRIVATE nexo_login_daemon nexo_login_view)
add_test(NAME login-unit COMMAND login-unit-tests)

find_package(Python3 COMPONENTS Interpreter)
find_program(NEXOWM_PROGRAM nexowm HINTS ${CMAKE_SOURCE_DIR}/../NexoWindowManager-X11/build/default)
if(Python3_FOUND)
  # With users, passwords and PAM's rules of their own, in namespaces.
  add_test(NAME login COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/run-isolated.sh
    ${Python3_EXECUTABLE} -m pytest -q -p no:cacheprovider ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(login PROPERTIES SKIP_RETURN_CODE 77 ENVIRONMENT
    "NEXO_LOGIN_BUILD=${CMAKE_BINARY_DIR};NEXOWM=${NEXOWM_PROGRAM};NDE_TESTS=${NDE_DIR}/tests")
endif()
