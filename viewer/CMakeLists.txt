# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# Neither display nor toolkit in here, so the unit tests need none.
add_library(viewer_logic STATIC src/pictures.cpp src/view.cpp)
target_include_directories(viewer_logic PUBLIC src)
target_link_libraries(viewer_logic PUBLIC nde_options)

add_executable(nexo-viewer src/main.cpp src/window.cpp src/picture.cpp)
target_link_libraries(nexo-viewer PRIVATE viewer_logic nde_ui)
target_compile_definitions(nexo-viewer PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-viewer)
install(FILES data/org.nexodesktop.Viewer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

nde_precompile(std viewer_logic)

nde_precompile(toolkit nexo-viewer)

if(BUILD_TESTING)
  add_executable(viewer-unit-tests tests/unit_tests.cpp)
  target_link_libraries(viewer-unit-tests PRIVATE viewer_logic)
  nde_precompile(std viewer-unit-tests)
  add_test(NAME viewer-unit COMMAND viewer-unit-tests)
endif()
