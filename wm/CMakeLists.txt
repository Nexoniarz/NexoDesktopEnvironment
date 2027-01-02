# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

pkg_check_modules(X REQUIRED IMPORTED_TARGET
  xcb-xinput xcb xcb-sync xcb-randr xcb-shape xcb-xfixes xcb-keysyms xcb-cursor xkbcommon cairo cairo-xcb pangocairo glib-2.0)

# No X11 in here, so the unit tests run without a display.
add_library(nexowm_logic STATIC src/geometry.cpp src/config.cpp src/shake.cpp)
target_include_directories(nexowm_logic PUBLIC src)
target_link_libraries(nexowm_logic PUBLIC nde_options)

add_executable(nexowm
  src/main.cpp src/wm.cpp src/properties.cpp src/layout.cpp src/actions.cpp src/drag.cpp
  src/events.cpp src/patience.cpp src/menu.cpp src/overlay.cpp src/decoration.cpp src/keys.cpp src/x11.cpp)
target_include_directories(nexowm SYSTEM PRIVATE third_party/reliefui)
target_link_libraries(nexowm PRIVATE nexowm_logic nde_alive PkgConfig::X Intl::Intl)
target_compile_definitions(nexowm PRIVATE
  NEXOWM_VERSION="${NDE_VERSION}"
  NEXOWM_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")

# Shadows, round corners and see-through windows; a program of its own.
pkg_check_modules(C REQUIRED IMPORTED_TARGET
  xcb xcb-xinput xcb-composite xcb-damage xcb-xfixes xcb-render xcb-present xcb-randr xcb-shape glib-2.0)
add_library(compositor_logic STATIC compositor/soft.cpp)
target_include_directories(compositor_logic PUBLIC compositor)
target_link_libraries(compositor_logic PUBLIC nde_options)
add_executable(nexo-compositor compositor/main.cpp compositor/compositor.cpp src/x11.cpp)
target_link_libraries(nexo-compositor PRIVATE compositor_logic nexowm_logic nde_alive PkgConfig::C Intl::Intl)
target_compile_definitions(nexo-compositor PRIVATE
  NEXOWM_VERSION="${NDE_VERSION}"
  NEXOWM_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")

install(TARGETS nexowm nexo-compositor)
install(FILES data/nexowm.conf.example DESTINATION ${CMAKE_INSTALL_DOCDIR})
install(FILES data/nexowm.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/xsessions)

nde_precompile(std nexowm_logic nexowm compositor_logic nexo-compositor)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
nde_translations(nexowm
  src/main.cpp src/overlay.cpp src/menu.cpp src/properties.cpp compositor/main.cpp)
