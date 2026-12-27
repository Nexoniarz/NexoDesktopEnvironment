# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz

# Configuration files; without the toolkit, for the unit tests.
add_library(nde_lines STATIC lines.cpp)
target_include_directories(nde_lines PUBLIC .)
target_link_libraries(nde_lines PUBLIC nde_options)

# What several programs of the desktop need.
add_library(nde_common STATIC x11.cpp dbus.cpp objects.cpp settings_client.cpp quit_signals.cpp)
target_include_directories(nde_common PUBLIC .)
target_link_libraries(nde_common PUBLIC nde_options nde_lines PkgConfig::XCB PkgConfig::DBUS ntk::ntk Intl::Intl)
