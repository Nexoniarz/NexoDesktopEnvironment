# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz

# Without the toolkit: what looks after the others has to be small.
add_executable(nexo-session src/main.cpp src/parts.cpp)
target_link_libraries(nexo-session PRIVATE nde_programs nde_x11 Intl::Intl)
target_compile_definitions(nexo-session PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-session)
# For display managers.
configure_file(data/nde.desktop.in nde.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/nde.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/xsessions)
nde_precompile(std nexo-session)
