# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

pkg_check_modules(FONTS REQUIRED IMPORTED_TARGET freetype2 fontconfig harfbuzz)
pkg_check_modules(PICTURES REQUIRED IMPORTED_TARGET libpng zlib)
pkg_check_modules(EPOXY REQUIRED IMPORTED_TARGET epoxy)
find_library(UTIL_LIBRARY util)  # forkpty, where the C library hasn't it

# The terminal without a window: what programs write, and what is to be seen.
add_library(nexo_vt STATIC src/vt/cell.cpp src/vt/terminal.cpp src/vt/parser.cpp src/vt/reading.cpp
  src/vt/images.cpp src/vt/decoding.cpp src/actions.cpp src/splits.cpp src/keys.cpp)
target_include_directories(nexo_vt PUBLIC src)
target_compile_definitions(nexo_vt PUBLIC NEXO_TERMINAL_VERSION="${NDE_VERSION}")
target_link_libraries(nexo_vt PUBLIC nde_lines PRIVATE PkgConfig::PICTURES)

add_executable(nexo-terminal src/main.cpp src/window.cpp src/screen.cpp src/split_view.cpp src/search_bar.cpp src/picture_file.cpp
  src/preferences.cpp src/session.cpp src/child.cpp src/options.cpp src/colours.cpp src/font.cpp
  src/drawings.cpp src/picture.cpp src/gl_painter.cpp src/soft_painter.cpp)
target_link_libraries(nexo-terminal PRIVATE nexo_vt nde_ui ntk::gl PkgConfig::FONTS PkgConfig::EPOXY
  Threads::Threads $<$<BOOL:${UTIL_LIBRARY}>:${UTIL_LIBRARY}>)
target_compile_definitions(nexo-terminal PRIVATE
  NDE_TEXT_DOMAIN="nexo-terminal" NEXO_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-terminal)
# The taskbar and the desktop look for it by this name.
install(FILES data/org.nexodesktop.Terminal.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

nde_precompile(std nexo_vt)

nde_precompile(toolkit nexo-terminal)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
nde_translations(nexo-terminal
  src/main.cpp src/window.cpp src/tabs.cpp src/search_bar.cpp src/preferences.cpp src/colours.cpp
  src/actions.cpp)
