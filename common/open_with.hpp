// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Which program opens a file: those that say they can, any other one, and the
// one that is used from now on. All programs with files show it in the same way.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "apps.hpp"
#include "mime.hpp"

namespace nde {

class Menu;

// The listed programs that open this type: the user's own first, the others by name.
std::vector<const App *> openers(const Apps &apps, const std::string &type);

struct OpenWith {
  std::string type;                            // of all the files
  std::vector<std::filesystem::path> files;
  std::string_view without{};                  // the id of the program that asks, which isn't offered
  const char *program = "";                    // its name for the window manager
};
// A menu "Open with" with these programs, any other one, and the choice of another default.
// `apps` and `types` stay for as long as the menu is open.
void add_open_with(Menu &menu, const Apps &apps, const MimeTypes &types, const OpenWith &what);

// A window with all programs for files of this type. `always`: whether it starts with "use it
// always"; true if a program was chosen, which is then the default if the user has left that on.
// Without `files` nothing is started, and the choice is always for always.
bool choose_program(const Apps &apps, const MimeTypes &types, const OpenWith &what, bool always);

}  // namespace nde
