// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Starts programs, and tells the user when one can't be started.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "apps.hpp"

namespace nde {

// `command` is the program's own or one with files, from split_command().
// One for the terminal gets the user's terminal around it.
void run_app(const Apps &apps, const App &app, const std::vector<std::string> &command);

// With the user's program for this type.
void open_file(const Apps &apps, const std::filesystem::path &file, const std::string &type);

}  // namespace nde
