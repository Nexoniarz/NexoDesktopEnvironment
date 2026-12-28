# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

add_executable(nexo-screenshot src/main.cpp src/grab.cpp src/area.cpp src/clipboard.cpp)
target_link_libraries(nexo-screenshot PRIVATE nde_ui)
target_compile_definitions(nexo-screenshot PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-screenshot)
install(FILES data/org.nexodesktop.Screenshot.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
nde_precompile(toolkit nexo-screenshot)
