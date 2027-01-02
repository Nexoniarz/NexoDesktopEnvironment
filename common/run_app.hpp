// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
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

// An AppImage. One that may not be run yet is only run when the user says so, and may from then on.
void run_appimage(const std::filesystem::path &file);
bool is_kept_appimage(const std::filesystem::path &file);  // it is among the programs
// Puts it there, with the name and the picture from inside of it where these can be read; or takes it away.
void keep_appimage(const std::filesystem::path &file, bool keep);

// With the user's program for this type. An AppImage is run.
void open_file(const Apps &apps, const std::filesystem::path &file, const std::string &type);

}  // namespace nde
