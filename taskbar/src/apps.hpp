// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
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
  std::string icon;
  std::string wm_class;  // StartupWMClass
  std::vector<std::string> categories;
  std::vector<std::string> command;  // without files to open
  std::vector<AppAction> actions;
  std::string folder;                // where to start it
  bool terminal = false;
  bool listed = true;  // in menus; others still tell whose a window is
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

// The Exec line as arguments; empty if it is broken.
std::vector<std::string> split_command(std::string_view exec, const App &app,
                                       const std::string &file);

class Apps {
 public:
  // The data folders in order: what comes first wins.
  void load(const std::vector<std::filesystem::path> &folders, const AppContext &context);

  const std::map<std::string, App> &all() const { return apps_; }
  const App *get(const std::string &id) const;
  // Whose window it is, by any of its names, best first (class, instance,
  // application ID).
  const App *of_window(const std::vector<std::string> &names) const;
  const App *with_category(std::string_view category) const;

 private:
  std::map<std::string, App> apps_;
  // Lower case names to IDs, the more certain ones first.
  std::map<std::string, std::string> by_class_, by_id_, by_short_id_, by_command_;
};

// $XDG_DATA_HOME and $XDG_DATA_DIRS, $XDG_CONFIG_HOME and $XDG_CONFIG_DIRS.
std::vector<std::filesystem::path> data_folders();
std::vector<std::filesystem::path> config_folders();

// The ID of the user's program for a type such as "inode/directory" (MIME
// Applications Specification), or "".
std::string default_app(std::string_view type, const Apps &apps);

}  // namespace nde
