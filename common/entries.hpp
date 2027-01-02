// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Changes to the files that all desktops share: the programs for types of
// files, and what starts with the session.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "apps.hpp"

namespace nde {

// The text of an INI file with another value for the key, or without it.
// All the rest stays, comments too.
std::string with_key(std::string_view text, std::string_view group, std::string_view key,
                     const std::optional<std::string> &value);

std::optional<std::string> read_key(const std::filesystem::path &file, std::string_view group, std::string_view key);
// Without a value the key goes away. False if it can't be saved, or if what is there can't be read.
bool save_key(const std::filesystem::path &file, std::string_view group, std::string_view key, const std::optional<std::string> &value);

// Makes the program the one for these types. False if it can't be saved.
// The terminal to use from now on, in the user's xdg-terminals.list.
bool set_terminal_app(const std::string &id);

bool set_default_app(const std::vector<std::string> &types, const std::string &id);

struct StartEntry {
  App app;
  bool on = true;
};
// All that could start with this desktop, by name.
std::vector<StartEntry> start_entries(const AppContext &context);
bool set_start_entry(const std::string &id, bool on);
// From now on this program starts too.
bool add_start_entry(const App &app);

}  // namespace nde
