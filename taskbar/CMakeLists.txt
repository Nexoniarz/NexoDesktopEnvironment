# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# Neither display nor toolkit in here, so the unit tests need none.
add_library(taskbar_logic STATIC src/settings.cpp src/place.cpp src/times.cpp)
target_include_directories(taskbar_logic PUBLIC src)
target_link_libraries(taskbar_logic PUBLIC nde_programs)

add_executable(nexo-taskbar src/main.cpp src/bar.cpp src/bar_buttons.cpp src/bar_hiding.cpp src/tasks.cpp
  src/weather_view.cpp src/missed.cpp src/clock_panel.cpp
  src/tray_items.cpp src/embedded_tray.cpp src/tray.cpp src/start_screen.cpp src/power.cpp
  src/quick_panel.cpp src/brightness.cpp src/media_keys.cpp src/battery_alert.cpp src/bluetooth_watch.cpp
  src/notify.cpp src/osd.cpp src/changes.cpp src/usb_watch.cpp src/cue_player.cpp)
target_link_libraries(nexo-taskbar PRIVATE taskbar_logic nde_devices nde_weather)
# Optional: without it nothing is told about USB devices other than disks.
pkg_check_modules(UDEV IMPORTED_TARGET libudev)
if(UDEV_FOUND)
  target_link_libraries(nexo-taskbar PRIVATE PkgConfig::UDEV)
  target_compile_definitions(nexo-taskbar PRIVATE NDE_HAS_UDEV)
endif()
target_compile_definitions(nexo-taskbar PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-taskbar)

nde_precompile(std taskbar_logic)

nde_precompile(toolkit nexo-taskbar)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
