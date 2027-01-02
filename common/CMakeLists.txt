# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Configuration files and the keys in them; without the toolkit, for the unit tests.
add_library(nde_lines STATIC lines.cpp shortcuts.cpp sizes.cpp)
target_include_directories(nde_lines PUBLIC .)
target_link_libraries(nde_lines PUBLIC nde_options)

# How a part of the desktop tells that it isn't stuck.
add_library(nde_alive STATIC alive.cpp)
target_include_directories(nde_alive PUBLIC .)
target_link_libraries(nde_alive PUBLIC nde_options)

# The windows of other programs; without the toolkit too.
add_library(nde_x11 STATIC x11.cpp resources.cpp)
target_include_directories(nde_x11 PUBLIC .)
target_link_libraries(nde_x11 PUBLIC nde_options PkgConfig::XCB)

# The installed programs, types of files, names of colours.
add_library(nde_programs STATIC apps.cpp program_entry.cpp appimage.cpp mounts.cpp launch.cpp mime.cpp colours.cpp colour_schemes.cpp file_work.cpp file_question.cpp
  entries.cpp flatpak.cpp keyboard_layouts.cpp themes.cpp cursor_file.cpp wallpaper_list.cpp senders.cpp colour_profile.cpp picture_size.cpp)
target_link_libraries(nde_programs PUBLIC nde_lines Intl::Intl)
# How the system tells what is mounted.
include(CheckSymbolExists)
check_symbol_exists(getmntent_r "stdio.h;mntent.h" NDE_HAS_GETMNTENT)
check_symbol_exists(getmntinfo "sys/param.h;sys/mount.h" NDE_HAS_GETMNTINFO)
foreach(way NDE_HAS_GETMNTENT NDE_HAS_GETMNTINFO)
  if(${way})
    target_compile_definitions(nde_programs PRIVATE ${way})
  endif()
endforeach()
# Where the server's keyboard layouts are; found at run time too.
pkg_check_modules(XKB_CONFIG REQUIRED xkeyboard-config)
pkg_get_variable(NDE_XKB_BASE xkeyboard-config xkb_base)
target_compile_definitions(nde_programs PRIVATE NDE_XKB_BASE="${NDE_XKB_BASE}")

# The monitors.
pkg_check_modules(RANDR REQUIRED IMPORTED_TARGET xcb-randr)
add_library(nde_displays STATIC displays.cpp displays_text.cpp)
target_link_libraries(nde_displays PUBLIC nde_x11 PkgConfig::RANDR)

# Whether anybody is there.
pkg_check_modules(XCB_SAVER REQUIRED IMPORTED_TARGET xcb-screensaver)
add_library(nde_idle STATIC idle.cpp)
target_link_libraries(nde_idle PUBLIC nde_x11 PkgConfig::XCB_SAVER)

# What several programs of the desktop need.
add_library(nde_common STATIC dbus.cpp objects.cpp settings_client.cpp quit_signals.cpp look.cpp cues.cpp send_cue.cpp notify.cpp session_part.cpp)
target_link_libraries(nde_common PUBLIC nde_alive nde_lines nde_x11 PkgConfig::DBUS ntk::ntk ntk::images Intl::Intl)

# The logos of the desktop and its programs: installed for others, and inside of the programs themselves.
set(logos "")
set(count 0)
foreach(program IN ITEMS Calculator Files Monitor NDE Screenshot Settings Terminal Viewer)
  set(file ${CMAKE_CURRENT_SOURCE_DIR}/logos/org.nexodesktop.${program}.svg)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
  file(READ ${file} drawing)
  string(APPEND logos "    {\"org.nexodesktop.${program}\", R\"svg(${drawing})svg\"},\n")
  math(EXPR count "${count} + 1")
  install(FILES ${file} DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endforeach()
# Pictures that users can give to programs.
file(GLOB pictures CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/logos/programs/nexo-program-*.svg)
foreach(file IN LISTS pictures)
  get_filename_component(name ${file} NAME_WE)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
  file(READ ${file} drawing)
  string(APPEND logos "    {\"${name}\", R\"svg(${drawing})svg\"},\n")
  math(EXPR count "${count} + 1")
endforeach()
install(FILES ${pictures} DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
configure_file(logos.hpp.in logos.hpp @ONLY)
install(FILES logos/org.nexodesktop.NDE-symbolic.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/symbolic/apps)
install(FILES logos/NDE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/nde)  # for fastfetch

# What they show in the same way.
add_library(nde_ui STATIC icons.cpp menus.cpp backdrop.cpp text.cpp style_picker.cpp
  wallpaper.cpp side_list.cpp drop_places.cpp facts.cpp run_app.cpp keep_appimage.cpp open_with.cpp
  tabs.cpp options_window.cpp form.cpp program_editor.cpp fit.cpp command.cpp portrait.cpp
  theme_import.cpp style_files.cpp thumbnails.cpp ask_for_files.cpp drives.cpp open_drive.cpp drive_info.cpp)
target_include_directories(nde_ui PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(nde_ui PUBLIC nde_common nde_programs ntk::images)

# What computer and system this is; without the toolkit.
add_library(nde_system STATIC system_info.cpp graphics_cards.cpp)
target_link_libraries(nde_system PUBLIC nde_lines Intl::Intl)
# Optional: without it only the kernel tells about the graphics cards.
pkg_check_modules(VULKAN IMPORTED_TARGET vulkan)
if(VULKAN_FOUND)
  target_link_libraries(nde_system PRIVATE PkgConfig::VULKAN)
  target_compile_definitions(nde_system PRIVATE NDE_HAS_VULKAN)
endif()

# The weather, and finding a place for it.
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
find_package(nlohmann_json REQUIRED)
add_library(nde_weather STATIC weather.cpp download.cpp)
target_link_libraries(nde_weather PUBLIC nde_common PRIVATE PkgConfig::CURL nlohmann_json::nlohmann_json)

# Networks, Bluetooth and sound.
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse)
add_library(nde_devices STATIC network.cpp bluetooth.cpp pairing.cpp sound.cpp device_lists.cpp
  batteries.cpp kernel_batteries.cpp hidpp.cpp receiver_batteries.cpp camera.cpp players.cpp power.cpp brightness.cpp)
target_link_libraries(nde_devices PUBLIC nde_ui PRIVATE PkgConfig::PULSE)
# Optional: without it nothing is told about USB devices other than disks, nor
# about devices that UPower forgets while they are charged.
pkg_check_modules(UDEV IMPORTED_TARGET GLOBAL libudev)
if(UDEV_FOUND)
  target_link_libraries(nde_devices PUBLIC PkgConfig::UDEV)
  target_compile_definitions(nde_devices PUBLIC NDE_HAS_UDEV)
  # For logind, before its own rule that gives the devices to who sits there (73-seat-late.rules).
  install(FILES data/70-nde-receivers.rules DESTINATION lib/udev/rules.d)
endif()

nde_precompile(std nde_lines nde_x11 nde_programs nde_displays nde_system)

nde_precompile(toolkit nde_common nde_ui nde_weather nde_devices)

if(BUILD_TESTING)
  add_executable(common-unit-tests tests/unit_tests.cpp)
  target_link_libraries(common-unit-tests PRIVATE nde_devices nde_ui nde_programs nde_displays nde_weather nde_system)
  nde_precompile(toolkit common-unit-tests)
  add_test(NAME common-unit COMMAND common-unit-tests)
endif()
