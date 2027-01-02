# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor toolkit in here, so the unit tests need none.
pkg_check_modules(WEBP REQUIRED IMPORTED_TARGET libwebp libwebpdemux)
add_library(viewer_logic STATIC src/pictures.cpp src/view.cpp src/plain_decoders.cpp src/library_decoders.cpp)
target_include_directories(viewer_logic PUBLIC src)
target_link_libraries(viewer_logic PUBLIC nde_options PRIVATE PkgConfig::WEBP)
# Optional: without them these kinds can't be shown.
pkg_check_modules(TIFF IMPORTED_TARGET libtiff-4)
if(TIFF_FOUND)
  target_link_libraries(viewer_logic PRIVATE PkgConfig::TIFF)
  target_compile_definitions(viewer_logic PRIVATE NEXO_HAS_TIFF)
endif()
pkg_check_modules(AVIF IMPORTED_TARGET libavif)
if(AVIF_FOUND)
  target_link_libraries(viewer_logic PRIVATE PkgConfig::AVIF)
  target_compile_definitions(viewer_logic PRIVATE NEXO_HAS_AVIF)
endif()

# Reads all kinds of pictures; nexo-files makes thumbnails with it.
add_library(nexo_pictures STATIC src/picture.cpp)
target_link_libraries(nexo_pictures PUBLIC viewer_logic nde_ui)

add_executable(nexo-viewer src/main.cpp src/window.cpp src/gallery.cpp)
target_link_libraries(nexo-viewer PRIVATE nexo_pictures nexo_files_view nde_devices)
target_compile_definitions(nexo-viewer PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-viewer)
install(FILES data/org.nexodesktop.Viewer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

nde_precompile(std viewer_logic)

nde_precompile(toolkit nexo_pictures nexo-viewer)

if(BUILD_TESTING)
  add_executable(viewer-unit-tests tests/unit_tests.cpp)
  target_link_libraries(viewer-unit-tests PRIVATE viewer_logic)
  nde_precompile(std viewer-unit-tests)
  add_test(NAME viewer-unit COMMAND viewer-unit-tests)
endif()
