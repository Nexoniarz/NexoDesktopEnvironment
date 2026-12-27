# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# What several programs of the desktop need.
add_library(nde_common STATIC x11.cpp dbus.cpp quit_signals.cpp)
target_include_directories(nde_common PUBLIC .)
target_link_libraries(nde_common PUBLIC nde_options PkgConfig::XCB PkgConfig::DBUS ntk::ntk Intl::Intl)
