// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Bookmarks of folders and addresses on the start screen. Each is an entry like those of
// programs, in the user's folder for them, which lists of programs leave out.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace nde {

// "nexo.org" is one of a page too. Empty if it can't be an address.
std::string bookmark_address(const std::string &typed);
std::string bookmark_entry(const std::string &name, const std::string &address);  // its text

// The id of the new one; nothing if it can't be written.
std::optional<std::string> add_bookmark(const std::filesystem::path &folder, const std::string &name, const std::string &address);
bool is_bookmark(const std::string &id);
void remove_bookmark(const std::filesystem::path &folder, const std::string &id);

}  // namespace nde
