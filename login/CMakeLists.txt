# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
cmake_minimum_required(VERSION 3.25)
project(nexo-login VERSION 26.12.01 LANGUAGES C CXX)
set(NEXO_LOGIN_VERSION "26.12.01")  # CMake drops the leading zero

option(NEXO_WERROR "Treat warnings as errors" ON)
option(NEXO_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
set(NEXO_X_SERVER "/usr/bin/X" CACHE FILEPATH "The X server to start when login.conf names none")
set(NDE_DIR "${CMAKE_SOURCE_DIR}/../NexoDesktopEnvironment" CACHE PATH
  "The source of the Nexo Desktop Environment, for what the programs share")
if(NOT EXISTS "${NDE_DIR}/common/CMakeLists.txt")
  message(FATAL_ERROR "NDE_DIR (${NDE_DIR}) has no source of the Nexo Desktop Environment")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
# Installed programs find libraries that are in unusual places, as with Nix.
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)
find_package(PkgConfig REQUIRED)
find_package(Intl REQUIRED)
find_package(X11 REQUIRED)
# Linux-PAM or OpenPAM; not all of them come with a file for pkg-config.
find_path(PAM_INCLUDE_DIR security/pam_appl.h REQUIRED)
find_library(PAM_LIBRARY pam REQUIRED)
# An installed NTK, or its build tree next to NDE.
find_package(NTK REQUIRED CONFIG HINTS ${CMAKE_SOURCE_DIR}/../../novatoolkit/build)
pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
pkg_check_modules(XCB_SAVER REQUIRED IMPORTED_TARGET xcb-screensaver)

# What the shared part expects from its project.
add_library(nde_options INTERFACE)
target_compile_options(nde_options INTERFACE
  -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 $<$<BOOL:${NEXO_WERROR}>:-Werror>)
if(NEXO_SANITIZE)
  target_compile_options(nde_options INTERFACE
    -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  target_link_options(nde_options INTERFACE -fsanitize=address,undefined)
endif()

include(CTest)
add_subdirectory(${NDE_DIR}/common nde-common)

set(NEXO_DATA_DIR ${CMAKE_INSTALL_FULL_DATADIR}/nexo-login)
add_library(nexo_login_core STATIC src/channel.cpp src/look_words.cpp src/authenticate.cpp)
target_include_directories(nexo_login_core PUBLIC src ${PAM_INCLUDE_DIR})
target_link_libraries(nexo_login_core PUBLIC nde_options ${PAM_LIBRARY})
target_compile_definitions(nexo_login_core PUBLIC
  NDE_TEXT_DOMAIN="nexo-login" NEXO_LOGIN_VERSION="${NEXO_LOGIN_VERSION}" NEXO_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")

# The part with rights has no toolkit and no graphics.
add_library(nexo_login_daemon STATIC src/daemon/config.cpp src/daemon/people.cpp src/daemon/processes.cpp
  src/daemon/server.cpp src/daemon/worker.cpp)
target_include_directories(nexo_login_daemon PUBLIC src/daemon)
target_link_libraries(nexo_login_daemon PUBLIC nexo_login_core nde_programs)
target_compile_definitions(nexo_login_daemon PUBLIC
  NEXO_X_SERVER="${NEXO_X_SERVER}" NEXO_GREETER="${CMAKE_INSTALL_FULL_LIBEXECDIR}/nexo-greeter"
  NEXO_SESSION_WRAPPER="${CMAKE_INSTALL_FULL_LIBEXECDIR}/nexo-login-session"
  NEXO_CONFIG_FILE="${CMAKE_INSTALL_FULL_SYSCONFDIR}/nexo/login.conf")
add_executable(nexo-login src/daemon/main.cpp)
target_link_libraries(nexo-login PRIVATE nexo_login_daemon)

add_library(nexo_login_view STATIC src/view/login_view.cpp src/view/picture_size.cpp src/view/computer_power.cpp)
target_include_directories(nexo_login_view PUBLIC src/view)
target_link_libraries(nexo_login_view PUBLIC nexo_login_core nde_ui)

add_executable(nexo-greeter src/greeter/main.cpp)
target_link_libraries(nexo-greeter PRIVATE nexo_login_view)
target_compile_definitions(nexo-greeter PRIVATE NEXO_LOGIN_DATA_DIR="${NEXO_DATA_DIR}")

add_executable(nexo-lock src/lock/main.cpp src/lock/lock_window.cpp)
target_link_libraries(nexo-lock PRIVATE nexo_login_view X11::X11)

add_executable(nexo-lock-watch src/lock/watch.cpp)
target_link_libraries(nexo-lock-watch PRIVATE nexo_login_core nde_common PkgConfig::XCB_SAVER)

install(TARGETS nexo-login RUNTIME DESTINATION ${CMAKE_INSTALL_SBINDIR})
install(TARGETS nexo-greeter RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
install(TARGETS nexo-lock nexo-lock-watch)
configure_file(data/login.conf.in login.conf @ONLY)
configure_file(data/nexo-login.service.in nexo-login.service @ONLY)
configure_file(data/nexo-login-session.in nexo-login-session @ONLY)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/nexo-login-session DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
install(FILES data/greeter-wm.conf DESTINATION ${CMAKE_INSTALL_DATADIR}/nexo-login)
# Examples: each system has its own way to put rules and services in their place.
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/login.conf ${CMAKE_CURRENT_BINARY_DIR}/nexo-login.service
  DESTINATION ${CMAKE_INSTALL_DATADIR}/nexo-login)
install(DIRECTORY data/pam.d DESTINATION ${CMAKE_INSTALL_DATADIR}/nexo-login)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
add_subdirectory(po)
