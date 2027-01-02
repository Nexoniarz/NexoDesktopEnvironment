# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor bus in here, so the unit tests need none.
add_library(notify_logic STATIC src/text.cpp)
target_include_directories(notify_logic PUBLIC src)
target_link_libraries(notify_logic PUBLIC nde_options)

add_executable(nexo-notify src/main.cpp src/bus.cpp src/popup.cpp src/center.cpp src/windows.cpp src/missed_bus.cpp)
target_link_libraries(nexo-notify PRIVATE
  notify_logic nde_common nde_programs ntk::images ntk::ntk)
target_compile_definitions(nexo-notify PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-notify)

nde_precompile(std notify_logic)

nde_precompile(toolkit nexo-notify)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
