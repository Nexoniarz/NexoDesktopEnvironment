# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# Without the toolkit: it runs all the time and shows nothing.
pkg_check_modules(XFIXES REQUIRED IMPORTED_TARGET xcb-xfixes)
add_executable(nexo-clipboard src/main.cpp src/keeper.cpp)
target_link_libraries(nexo-clipboard PRIVATE nde_x11 PkgConfig::XFIXES Intl::Intl)
target_compile_definitions(nexo-clipboard PRIVATE
  NDE_VERSION="${NDE_VERSION}" NDE_LOCALE_DIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
install(TARGETS nexo-clipboard)
nde_precompile(std nexo-clipboard)
