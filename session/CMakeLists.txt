# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Without the toolkit: what looks after the others has to be small.
add_executable(nexo-session src/main.cpp src/parts.cpp)
target_link_libraries(nexo-session PRIVATE nde_alive nde_programs nde_x11 Intl::Intl)
target_compile_definitions(nexo-session PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")

# A program of its own, as it does need the toolkit.
# Its picture is inside, as it has to work when other things don't.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/broken-monitor.svg)
file(READ data/broken-monitor.svg NDE_BROKEN_MONITOR)
configure_file(src/rescue_picture.hpp.in rescue_picture.hpp @ONLY)
add_executable(nexo-rescue src/rescue.cpp)
target_include_directories(nexo-rescue PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(nexo-rescue PRIVATE nde_common ntk::images ntk::ntk)
target_compile_definitions(nexo-rescue PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-session nexo-rescue)
# For display managers.
configure_file(data/nde.desktop.in nde.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/nde.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/xsessions)
nde_precompile(std nexo-session)
nde_precompile(toolkit nexo-rescue)
