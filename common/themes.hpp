// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The installed themes, by the names of their folders.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace nde {

// Folders with themes in them, such as those in XDG_DATA_DIRS with "/themes".
std::vector<std::string> gtk_themes(const std::vector<std::filesystem::path> &folders);  // without ours
std::vector<std::string> icon_themes(const std::vector<std::filesystem::path> &folders);  // without cursors

// Where they are: `kind` is "themes" or "icons".
std::vector<std::filesystem::path> theme_folders(const std::string &kind);

}  // namespace nde
