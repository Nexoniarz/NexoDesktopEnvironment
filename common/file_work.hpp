// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Work with files: always one step that happens or doesn't, and nothing is
// overwritten. Each returns 0, or the errno of what failed.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace nde {

// A path as it is in file:// addresses: everything but plain letters as %XX.
std::string escape_path(const std::string &path);

// "file:///home/a%20b" and back. A list has one in each line; what isn't a file
// on this computer is left out.
std::string file_address(const std::filesystem::path &file);
std::string unescape_path(const std::string &escaped);
std::vector<std::filesystem::path> files_from_addresses(const std::string &text);

// Moves it to the trash of the user (FreeDesktop.org Trash Specification 1.0).
// EXDEV for a file on another disk, as moving that one wouldn't be one step.
int move_to_trash(const std::filesystem::path &file, const std::filesystem::path &data_home);

// EEXIST when there is one with this name, EINVAL when it can't be a name.
int rename_file(const std::filesystem::path &file, const std::string &name);

// The name, or the first free one with a number: "photo.jpg", "photo 2.jpg".
std::string free_name(const std::filesystem::path &folder, const std::string &name);

// With a number after the name when it is taken; `name` is then the one it got.
int make_folder(const std::filesystem::path &parent, std::string &name);
int make_file(const std::filesystem::path &parent, std::string &name);  // an empty one

}  // namespace nde
