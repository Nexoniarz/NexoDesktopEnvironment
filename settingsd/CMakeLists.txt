# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor bus in here, so the unit tests need none.
add_library(settings_logic STATIC src/store.cpp src/warmth.cpp src/borrowed.cpp src/xsettings_text.cpp)
target_include_directories(settings_logic PUBLIC src)
target_link_libraries(settings_logic PUBLIC nde_programs nde_x11 saver_list)

pkg_check_modules(XI REQUIRED IMPORTED_TARGET xi x11 xcursor xfixes)
pkg_check_modules(DPMS REQUIRED IMPORTED_TARGET xcb-dpms)
add_executable(nexo-settingsd src/main.cpp src/service.cpp src/screen_colours.cpp src/input.cpp
  src/xsettings.cpp src/gtk_shape.cpp src/gtk_theme.cpp src/gtk2_theme.cpp src/other_toolkits.cpp src/cursors.cpp src/screen_power.cpp
  src/headphone_battery.cpp)
target_link_libraries(nexo-settingsd PRIVATE settings_logic nde_common nde_displays PkgConfig::XI PkgConfig::DPMS ntk::ntk ntk::images)
target_compile_definitions(nexo-settingsd PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-settingsd)
# The bus starts it for the first program that asks.
configure_file(data/org.nexodesktop.Settings.service.in org.nexodesktop.Settings.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.nexodesktop.Settings.service
  DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)

nde_precompile(std settings_logic)

nde_precompile(toolkit nexo-settingsd)

if(BUILD_TESTING)
  add_executable(settingsd-unit-tests tests/unit_tests.cpp)
  target_link_libraries(settingsd-unit-tests PRIVATE settings_logic)
  nde_precompile(std settingsd-unit-tests)
  add_test(NAME settingsd-unit COMMAND settingsd-unit-tests)
endif()
