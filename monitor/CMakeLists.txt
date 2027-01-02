# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor toolkit in here, so the unit tests need none.
add_library(monitor_logic STATIC src/sampler.cpp src/nvidia.cpp src/usage.cpp)
target_include_directories(monitor_logic PUBLIC src)
target_link_libraries(monitor_logic PUBLIC nde_options PRIVATE ${CMAKE_DL_LIBS})

pkg_check_modules(XRES REQUIRED IMPORTED_TARGET xcb-res)
add_executable(nexo-monitor src/main.cpp src/window.cpp src/windows.cpp src/table.cpp src/performance.cpp)
target_link_libraries(nexo-monitor PRIVATE monitor_logic nde_ui nde_system PkgConfig::XRES)
target_compile_definitions(nexo-monitor PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-monitor)
install(FILES data/org.nexodesktop.Monitor.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

nde_precompile(std monitor_logic)

nde_precompile(toolkit nexo-monitor)

if(BUILD_TESTING)
  add_executable(monitor-unit-tests tests/unit_tests.cpp)
  target_link_libraries(monitor-unit-tests PRIVATE monitor_logic)
  nde_precompile(std monitor-unit-tests)
  add_test(NAME monitor-unit COMMAND monitor-unit-tests)
endif()
