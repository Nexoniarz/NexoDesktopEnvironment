// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Windows to change a program as the user sees it, to make a new one, and to
// choose a picture for it. Each is open while its function runs.
#pragma once

#include <optional>
#include <string>

#include "apps.hpp"

namespace nde {

// `program` is the name of who asks, for the window manager. True if something was changed.
bool edit_program(const Apps &apps, const App &app, const char *program);
// The ID of the new one.
std::optional<std::string> new_program(const Apps &apps, const char *program);

// The name of a picture or a file, or nothing if the user has thought better of it. `first` is the
// one that the program has by itself; empty: none.
std::optional<std::string> choose_icon(const Apps &apps, const std::string &now, const std::string &first, const char *program);

}  // namespace nde
