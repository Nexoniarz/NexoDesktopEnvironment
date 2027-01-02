// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The places that programs with files show at the left: the folders of the
// user, and the bookmarks that they share with GTK's programs.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nexo {

std::string folder_name(std::string_view kind);  // of a UserFolder, to show
const char *folder_icon(std::string_view kind);
std::string shown_name(const std::filesystem::path &path);

std::filesystem::path bookmarks_file();
// With the names that some of them have.
std::vector<std::pair<std::filesystem::path, std::string>> read_bookmarks(const std::filesystem::path &file);

}  // namespace nexo
