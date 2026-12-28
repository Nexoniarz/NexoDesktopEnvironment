# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# Without the toolkit, for the unit tests.
add_library(settings_answers STATIC src/answers.cpp)
target_include_directories(settings_answers PUBLIC src)
target_link_libraries(settings_answers PUBLIC nde_options)

add_executable(nexo-settings src/main.cpp src/window.cpp src/pages.cpp src/appearance_page.cpp src/background_page.cpp
  src/computer_pages.cpp src/shortcuts_page.cpp
  src/hardware_pages.cpp src/system_pages.cpp src/device_pages.cpp src/network_page.cpp src/network_dialogs.cpp src/taskbar_pages.cpp
  src/about_page.cpp src/display_map.cpp)
target_link_libraries(nexo-settings PRIVATE settings_answers nde_devices nde_displays nde_programs nde_weather nde_system)
target_compile_definitions(nexo-settings PRIVATE
  NDE_TEXT_DOMAIN="nexo-settings" NEXO_SETTINGS_VERSION="${NDE_VERSION}"
  NDE_VERSION="${NDE_VERSION}"
  NEXO_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-settings)
# The taskbar and the desktop look for it by this name.
install(FILES data/org.nexodesktop.Settings.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

nde_precompile(std settings_answers)

nde_precompile(toolkit nexo-settings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
nde_translations(nexo-settings
  src/main.cpp src/window.cpp src/pages.cpp src/appearance_page.cpp src/background_page.cpp
  src/computer_pages.cpp src/shortcuts_page.cpp src/hardware_pages.cpp src/system_pages.cpp
  src/device_pages.cpp src/network_page.cpp src/network_dialogs.cpp src/taskbar_pages.cpp src/about_page.cpp
  src/display_map.cpp)
