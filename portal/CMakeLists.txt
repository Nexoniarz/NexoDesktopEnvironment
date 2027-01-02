# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

add_executable(nexo-portal src/main.cpp src/portal.cpp src/file_dialog.cpp src/request.cpp)
target_link_libraries(nexo-portal PRIVATE nde_common nde_ui nde_programs ntk::ntk ntk::images)
target_compile_definitions(nexo-portal PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-portal)
nde_precompile(toolkit nexo-portal)

# The bus starts it for xdg-desktop-portal, which finds it by the other two.
set(NAME org.freedesktop.impl.portal.desktop.nde)
configure_file(data/${NAME}.service.in ${NAME}.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${NAME}.service DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
install(FILES data/nde.portal DESTINATION ${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal/portals)
install(FILES data/nde-portals.conf DESTINATION ${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal)
