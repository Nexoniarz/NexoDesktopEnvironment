# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# Neither display nor toolkit in here, so the unit tests need none.
add_library(taskbar_logic STATIC src/apps.cpp src/settings.cpp src/launch.cpp
  src/colours.cpp)
target_include_directories(taskbar_logic PUBLIC src)
target_link_libraries(taskbar_logic PUBLIC nde_options nde_lines)

pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse)
add_executable(nexo-taskbar src/main.cpp src/bar.cpp src/menus.cpp src/icons.cpp src/tasks.cpp
  src/tray_items.cpp src/embedded_tray.cpp src/tray.cpp src/start_screen.cpp src/power.cpp
  src/backdrop.cpp src/style_picker.cpp src/quick_panel.cpp src/network.cpp src/bluetooth.cpp
  src/sound.cpp src/brightness.cpp src/text.cpp)
target_link_libraries(nexo-taskbar PRIVATE taskbar_logic nde_common PkgConfig::PULSE ntk::images ntk::ntk)
target_compile_definitions(nexo-taskbar PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-taskbar)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
