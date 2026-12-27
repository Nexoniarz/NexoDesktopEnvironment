# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
cmake_minimum_required(VERSION 3.25)
# Versions are dates, YY.MM.NN, as in the other projects.
project(nexowm VERSION 26.12.01 LANGUAGES CXX)
set(NEXOWM_VERSION "26.12.01")  # CMake drops the leading zero

option(NEXOWM_WERROR "Treat warnings as errors" ON)
option(NEXOWM_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)
find_package(Intl REQUIRED)
pkg_check_modules(X REQUIRED IMPORTED_TARGET
  xcb-xinput xcb xcb-randr xcb-shape xcb-xfixes xcb-keysyms xcb-cursor xkbcommon cairo cairo-xcb pangocairo glib-2.0)

add_library(nexowm_options INTERFACE)
target_compile_options(nexowm_options INTERFACE
  -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 $<$<BOOL:${NEXOWM_WERROR}>:-Werror>)
if(NEXOWM_SANITIZE)
  target_compile_options(nexowm_options INTERFACE
    -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  target_link_options(nexowm_options INTERFACE -fsanitize=address,undefined)
endif()

# No X11 in here, so the unit tests run without a display.
add_library(nexowm_logic STATIC src/geometry.cpp src/config.cpp)
target_include_directories(nexowm_logic PUBLIC src)
target_link_libraries(nexowm_logic PUBLIC nexowm_options)

add_executable(nexowm
  src/main.cpp src/wm.cpp src/properties.cpp src/layout.cpp src/actions.cpp src/drag.cpp
  src/events.cpp src/overlay.cpp src/decoration.cpp src/keys.cpp src/x11.cpp)
target_include_directories(nexowm SYSTEM PRIVATE third_party/reliefui)
target_link_libraries(nexowm PRIVATE nexowm_logic PkgConfig::X Intl::Intl)
target_compile_definitions(nexowm PRIVATE
  NEXOWM_VERSION="${NEXOWM_VERSION}"
  NEXOWM_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")

# Shadows, round corners and see-through windows; a program of its own.
pkg_check_modules(C REQUIRED IMPORTED_TARGET
  xcb xcb-xinput xcb-composite xcb-damage xcb-xfixes xcb-render xcb-present xcb-randr xcb-shape glib-2.0)
add_library(compositor_logic STATIC compositor/soft.cpp)
target_include_directories(compositor_logic PUBLIC compositor)
target_link_libraries(compositor_logic PUBLIC nexowm_options)
add_executable(nexo-compositor compositor/main.cpp compositor/compositor.cpp src/x11.cpp)
target_link_libraries(nexo-compositor PRIVATE compositor_logic nexowm_logic PkgConfig::C Intl::Intl)
target_compile_definitions(nexo-compositor PRIVATE
  NEXOWM_VERSION="${NEXOWM_VERSION}"
  NEXOWM_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")

install(TARGETS nexowm nexo-compositor)
install(FILES data/nexowm.conf.example DESTINATION ${CMAKE_INSTALL_DOCDIR})
install(FILES data/nexowm.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/xsessions)

find_program(MSGFMT msgfmt)
if(MSGFMT)
  file(STRINGS po/LINGUAS languages REGEX "^[a-zA-Z]")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS po/LINGUAS)
  foreach(language IN LISTS languages)
    set(mo ${CMAKE_BINARY_DIR}/locale/${language}/LC_MESSAGES/nexowm.mo)
    add_custom_command(OUTPUT ${mo}
      COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/locale/${language}/LC_MESSAGES
      COMMAND ${MSGFMT} --check -o ${mo} ${CMAKE_SOURCE_DIR}/po/${language}.po
      DEPENDS po/${language}.po VERBATIM)
    list(APPEND mo_files ${mo})
  endforeach()
  add_custom_target(translations ALL DEPENDS ${mo_files})
  install(DIRECTORY ${CMAKE_BINARY_DIR}/locale/ DESTINATION ${CMAKE_INSTALL_LOCALEDIR})
else()
  message(WARNING "msgfmt not found: building without translations")
endif()

# "cmake --build build/default --target update-translations" after changing
# texts: rewrites the template and merges it into every language.
find_program(XGETTEXT xgettext)
find_program(MSGMERGE msgmerge)
if(XGETTEXT AND MSGMERGE)
  set(merge_commands)
  foreach(language IN LISTS languages)
    list(APPEND merge_commands
      COMMAND ${MSGMERGE} --quiet --update --backup=none po/${language}.po po/nexowm.pot)
  endforeach()
  add_custom_target(update-translations
    COMMAND ${XGETTEXT} --c++ --keyword=_ --add-comments=TRANSLATORS --from-code=UTF-8
      --package-name=nexowm --copyright-holder=Nexoniarz -o po/nexowm.pot
      src/main.cpp src/overlay.cpp src/properties.cpp compositor/main.cpp
    ${merge_commands}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} VERBATIM)
endif()

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
