# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Neither display nor toolkit in here, so the unit tests need none.
add_library(taskbar_logic STATIC src/settings.cpp src/bookmarks.cpp src/place.cpp src/times.cpp)
target_include_directories(taskbar_logic PUBLIC src)
target_link_libraries(taskbar_logic PUBLIC nde_programs)

pkg_check_modules(PICTURES REQUIRED IMPORTED_TARGET xcb-composite xcb-render)
add_executable(nexo-taskbar src/main.cpp src/bar.cpp src/bar_buttons.cpp src/bar_hiding.cpp src/tasks.cpp
  src/window_pictures.cpp src/previews.cpp src/bar_previews.cpp
  src/weather_view.cpp src/music_view.cpp src/missed.cpp src/clock_panel.cpp
  src/tray_items.cpp src/embedded_tray.cpp src/tray.cpp src/start_screen.cpp src/desks.cpp src/finder.cpp src/store_window.cpp src/start_finding.cpp src/start_editing.cpp src/start_groups.cpp src/app_tile.cpp src/power.cpp
  src/quick_panel.cpp src/brightness.cpp src/media_keys.cpp src/battery_alert.cpp src/bluetooth_watch.cpp
  src/notify.cpp src/osd.cpp src/changes.cpp src/usb_watch.cpp src/cue_player.cpp)
target_link_libraries(nexo-taskbar PRIVATE taskbar_logic nde_devices nde_weather PkgConfig::PICTURES)
target_compile_definitions(nexo-taskbar PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-taskbar)

nde_precompile(std taskbar_logic)

nde_precompile(toolkit nexo-taskbar)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
