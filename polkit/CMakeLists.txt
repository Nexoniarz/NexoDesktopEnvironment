# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

set(NDE_POLKIT_HELPER "" CACHE FILEPATH "polkit-agent-helper-1, if it is at an unusual place")

# Neither display nor bus in here, so the unit tests need none.
add_library(polkit_logic STATIC src/words.cpp)
target_include_directories(polkit_logic PUBLIC src)
target_link_libraries(polkit_logic PUBLIC nde_options)

add_executable(nexo-polkit-agent src/main.cpp src/agent.cpp src/helper.cpp src/question.cpp)
target_link_libraries(nexo-polkit-agent PRIVATE polkit_logic nde_common nde_ui ntk::ntk)
target_compile_definitions(nexo-polkit-agent PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}" NDE_POLKIT_HELPER="${NDE_POLKIT_HELPER}")
install(TARGETS nexo-polkit-agent)

nde_precompile(std polkit_logic)
nde_precompile(toolkit nexo-polkit-agent)

if(BUILD_TESTING)
  add_executable(polkit-unit-tests tests/unit_tests.cpp)
  target_link_libraries(polkit-unit-tests PRIVATE polkit_logic)
  nde_precompile(std polkit-unit-tests)
  add_test(NAME polkit-unit COMMAND polkit-unit-tests)
endif()
