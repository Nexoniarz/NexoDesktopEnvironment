// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Changing what the user sees of a program: its name, description, picture and
// command. Entries of the system aren't ours to write, so the user gets an
// entry with the same ID, which wins. It says what was changed in it. All the
// rest still comes from the system's entry, or an update of the program would
// leave the user with the old command. No toolkit in here.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "apps.hpp"

namespace nde {

struct ProgramFields {
  std::string name{}, comment{}, icon{};
  std::string exec{};    // as in the entry, with its codes such as %U
  std::string folder{};  // where it starts
  bool terminal = false;
  bool listed = true;  // in menus
  bool operator==(const ProgramFields &) const = default;
};
ProgramFields fields_of(const App &app);
// As they were before the user changed them; the same ones if nothing was changed.
ProgramFields former_fields(const App &app, const AppContext &context);

// An entry that was made here: there is nothing to go back to, but it can be deleted.
bool is_own_program(const std::string &id);

// False if it can't be saved.
bool save_program(const App &app, const ProgramFields &wanted, const AppContext &context);
bool restore_program(const App &app);  // as it was before all changes
bool delete_program(const App &app);   // one of our own
// The ID of a new program.
std::optional<std::string> add_program(const ProgramFields &fields);

// A file as a command: in quotes, with what has a meaning there escaped. Nothing for a name with a line end.
std::optional<std::string> quoted_command(const std::filesystem::path &file);

// A copy of a picture that the user has chosen, as the file may go; nothing if it can't be made.
std::optional<std::filesystem::path> keep_picture(const std::filesystem::path &file);
// Deletes such a copy; does nothing to other pictures.
void forget_picture(const std::string &icon);

// For those who read entries: whether the user has changed this one, which keys, and whether
// it was the user's own before (and not the system's).
struct ChangedKeys {
  std::vector<std::string> keys;
  bool own = false;
};
std::optional<ChangedKeys> changed_keys(std::string_view text);
// The entry of the system with the user's changes.
std::string with_changes(std::string_view system, std::string_view changed);

}  // namespace nde
