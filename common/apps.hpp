// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The installed programs, from their .desktop files (Desktop Entry
// Specification 1.5).
#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

// Something else a program can start with, such as "New private window".
struct AppAction {
  std::string name;
  std::vector<std::string> command;
};

struct App {
  std::string id;  // "org.kde.kate.desktop"
  std::string name;
  std::string comment;  // what it is for; may be empty
  std::string icon;
  std::string wm_class;  // StartupWMClass
  std::vector<std::string> categories;
  std::vector<std::string> command;  // without files to open
  std::vector<AppAction> actions;
  std::string folder;                // where to start it
  std::string exec, file;            // as in the entry; and the entry itself
  std::vector<std::string> types;    // of files it opens
  bool terminal = false;
  bool for_us = true;  // in this desktop, and installed
  bool autostart = true;
  bool listed = true;  // in menus; others still tell whose a window is
  bool no_display = false;   // because its entry says so
  // The user has changed it, see program_entry.hpp. Then `file` is the user's entry, and this one
  // the system's; empty if it was the user's before too.
  bool changed = false;
  std::string original;
};

// What the entries depend on.
struct AppContext {
  std::string locale;                 // "pl_PL.UTF-8"
  std::vector<std::string> desktops;  // XDG_CURRENT_DESKTOP
  std::vector<std::filesystem::path> path;  // where commands are looked for
  static AppContext from_environment();
};

// nullopt for a file that isn't a program; an entry that says "Hidden" gives
// an App without a command, as it hides those with the same ID.
std::optional<App> parse_app(std::string_view text, const std::string &id,
                             const std::string &file, const AppContext &context);

// The Exec line as arguments; empty if it is broken. `open` is a file to open.
std::vector<std::string> split_command(std::string_view exec, const App &app,
                                       const std::string &file, const std::string &open = {});

class Apps {
 public:
  // The data folders in order: what comes first wins. Reads nothing again, and
  // returns false, while none of the files and folders has changed.
  bool load(const std::vector<std::filesystem::path> &folders, const AppContext &context);

  const std::map<std::string, App> &all() const { return apps_; }
  const App *get(const std::string &id) const;
  // Whose window it is, by any of its names, best first (class, instance,
  // application ID).
  const App *of_window(const std::vector<std::string> &names) const;
  const App *with_category(std::string_view category) const;

 private:
  std::map<std::string, App> apps_;
  std::string stamp_;  // of all that this was made of
  // Lower case names to IDs, the more certain ones first.
  std::map<std::string, std::string> by_class_, by_id_, by_short_id_, by_command_;
};

// $XDG_DATA_HOME and $XDG_DATA_DIRS, $XDG_CONFIG_HOME and $XDG_CONFIG_DIRS.
// Whether this command can be started: its name is in PATH.
bool has_program(const std::string &command);

std::vector<std::filesystem::path> data_folders();
std::vector<std::filesystem::path> config_folders();

// The ID of the user's program for a type such as "inode/directory" (MIME
// Applications Specification), or "".
std::string default_app(std::string_view type, const Apps &apps);

// The same, or else any program that opens the type; nullptr if none does.
const App *app_for_type(const std::string &type, const Apps &apps);

// The user's terminal: the first one in xdg-terminals.list (Default Terminal
// Execution Specification), or else NexoTerminal, or any; nullptr if there is none.
const App *terminal_app(const Apps &apps);

// What the user and the system want to have started with the desktop (Desktop
// Application Autostart Specification).
std::vector<App> autostart_programs(const std::vector<std::filesystem::path> &folders,
                                    const AppContext &context);

}  // namespace nde
