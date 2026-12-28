// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Themes from the web: an archive or a folder with one or several of them,
// for pointers, icons or GTK, put where programs find them.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "command.hpp"

namespace nde {

struct FoundTheme {
  std::filesystem::path folder;
  std::string name;
  bool icons = false, cursors = false, gtk = false;
};
// What is in this folder and those below it. `outer_name` is for a theme whose
// files are in the folder itself.
std::vector<FoundTheme> find_themes_in(const std::filesystem::path &folder, const std::string &outer_name);

// Takes out what a theme has no use for: links to places outside of `folder`,
// pipes and the like. False if it can't be done.
bool make_harmless(const std::filesystem::path &folder);

// "Name-1.2.tar.gz" without its endings; empty if it isn't an archive we know.
std::string archive_name(const std::filesystem::path &file);

class ThemeImport {
 public:
  struct Result {
    std::vector<FoundTheme> themes;  // installed now
    std::string trouble;             // for people; empty if all went well
  };
  // `done` comes once, never before this has returned, and may delete it.
  ThemeImport(const std::filesystem::path &source, const std::filesystem::path &home, std::function<void(const Result &)> done);
  ~ThemeImport();
  ThemeImport(const ThemeImport &) = delete;
  ThemeImport &operator=(const ThemeImport &) = delete;

 private:
  void start(const std::filesystem::path &source);
  void fail(const std::string &trouble);
  void unpacked(const Command::Result &result);
  Result install() const;
  static void on_done(void *self);

  const std::filesystem::path home_;
  std::function<void(const Result &)> done_;
  std::filesystem::path unpacked_;  // removed at the end
  std::string name_;
  Result result_;
  std::unique_ptr<Command> command_;
};

// Asks for an archive; "" if none was chosen.
std::string choose_archive();

}  // namespace nde
