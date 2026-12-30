# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

set(NEXO_X_SERVER "/usr/bin/X" CACHE FILEPATH "The X server to start when login.conf names none")
find_package(X11 REQUIRED)
# Linux-PAM or OpenPAM; not all of them come with a file for pkg-config.
find_path(PAM_INCLUDE_DIR security/pam_appl.h REQUIRED)
find_library(PAM_LIBRARY pam REQUIRED)
pkg_check_modules(XCB_SAVER REQUIRED IMPORTED_TARGET xcb-screensaver)

set(NEXO_DATA_DIR ${CMAKE_INSTALL_FULL_DATADIR}/nexo-login)
add_library(nexo_login_core STATIC src/channel.cpp src/door.cpp src/look_words.cpp src/authenticate.cpp)
target_include_directories(nexo_login_core PUBLIC src ${PAM_INCLUDE_DIR})
target_link_libraries(nexo_login_core PUBLIC nde_lines ${PAM_LIBRARY})
# The BSDs have it; Linux tells the same through an option of the socket.
include(CheckSymbolExists)
check_symbol_exists(getpeereid "sys/types.h;unistd.h" NEXO_HAS_GETPEEREID)
if(NEXO_HAS_GETPEEREID)
  target_compile_definitions(nexo_login_core PRIVATE NEXO_HAS_GETPEEREID)
endif()
target_compile_definitions(nexo_login_core PUBLIC
  NDE_TEXT_DOMAIN="nexo-login" NEXO_LOGIN_VERSION="${NDE_VERSION}" NEXO_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")

# The part with rights has no toolkit and no graphics.
add_library(nexo_login_daemon STATIC src/daemon/config.cpp src/daemon/people.cpp src/daemon/processes.cpp
  src/daemon/server.cpp src/daemon/worker.cpp src/daemon/signals.cpp src/daemon/terminals.cpp
  src/daemon/place.cpp src/daemon/supervisor.cpp)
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

nde_precompile(std nexo_login_core nexo_login_daemon nexo-login)

nde_precompile(toolkit nexo_login_view nexo-greeter nexo-lock nexo-lock-watch)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
nde_translations(nexo-login
  src/daemon/main.cpp src/greeter/main.cpp src/lock/main.cpp src/lock/lock_window.cpp
  src/view/login_view.cpp src/view/computer_power.cpp)
