# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Without the toolkit, for the unit tests.
include(CheckIncludeFileCXX)
include(CheckSymbolExists)
include(CMakePushCheckState)
add_library(settings_answers STATIC src/answers.cpp src/passwords.cpp)
# Hashes of passwords: a library on Linux and FreeBSD, part of libc elsewhere.
find_library(CRYPT_LIBRARY crypt)
check_include_file_cxx(crypt.h NEXO_HAS_CRYPT_H)
if(CRYPT_LIBRARY)
  target_link_libraries(settings_answers PRIVATE ${CRYPT_LIBRARY})
endif()
if(NEXO_HAS_CRYPT_H)
  cmake_push_check_state()
  if(CRYPT_LIBRARY)
    list(APPEND CMAKE_REQUIRED_LIBRARIES ${CRYPT_LIBRARY})
  endif()
  check_symbol_exists(crypt_gensalt crypt.h NEXO_HAS_CRYPT_GENSALT)
  cmake_pop_check_state()
  if(NEXO_HAS_CRYPT_GENSALT)
    target_compile_definitions(settings_answers PRIVATE NEXO_HAS_CRYPT_GENSALT)
  endif()
endif()
target_include_directories(settings_answers PUBLIC src)
target_link_libraries(settings_answers PUBLIC nde_options)

# Pictures for people, inside of the program.
set(faces "")
set(names "")
set(count 0)
foreach(face IN ITEMS cat penguin robot duck rocket planet mountains crystals orb balloon mushroom cactus donut icecream gamepad)
  set(file ${CMAKE_CURRENT_SOURCE_DIR}/portraits/${face}.jpg)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
  file(READ ${file} bytes HEX)
  string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
  string(APPEND faces "inline constexpr unsigned char k_${face}[] = {${bytes}};\n")
  string(APPEND names "    std::span<const unsigned char>(k_${face}),\n")
  math(EXPR count "${count} + 1")
endforeach()
configure_file(src/faces.hpp.in faces.hpp @ONLY)

add_executable(nexo-settings src/main.cpp src/window.cpp src/pages.cpp src/appearance_page.cpp src/background_page.cpp src/screensaver_page.cpp src/scheme_dialog.cpp
  src/computer_pages.cpp src/shortcuts_page.cpp
  src/hardware_pages.cpp src/controllers_page.cpp src/overlay.cpp src/overlay_pages.cpp src/overlay_functions.cpp src/system_pages.cpp src/device_pages.cpp src/network_page.cpp src/network_dialogs.cpp src/taskbar_pages.cpp
  src/about_page.cpp src/display_map.cpp src/accounts.cpp src/accounts_page.cpp src/account_dialogs.cpp src/former_pictures.cpp src/font_list.cpp)
target_link_libraries(nexo-settings PRIVATE settings_answers nde_savers nexo_pictures nde_devices nde_displays nde_programs nde_weather nde_system nde_pads monitor_logic)
# Which fonts there are.
pkg_check_modules(FONT_LIST REQUIRED IMPORTED_TARGET fontconfig)
target_link_libraries(nexo-settings PRIVATE PkgConfig::FONT_LIST)
target_include_directories(nexo-settings PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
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
  src/main.cpp src/window.cpp src/pages.cpp src/appearance_page.cpp src/background_page.cpp src/screensaver_page.cpp src/scheme_dialog.cpp
  src/computer_pages.cpp src/shortcuts_page.cpp src/hardware_pages.cpp src/controllers_page.cpp src/overlay.cpp src/overlay_pages.cpp src/overlay_functions.cpp src/system_pages.cpp
  src/device_pages.cpp src/network_page.cpp src/network_dialogs.cpp src/taskbar_pages.cpp src/about_page.cpp
  src/display_map.cpp src/accounts_page.cpp src/account_dialogs.cpp src/former_pictures.cpp)
