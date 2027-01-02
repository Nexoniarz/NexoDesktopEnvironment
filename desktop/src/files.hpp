// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What is on the desktop: the files in the user's folder for it, and places
// such as the disks.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "apps.hpp"
#include "mime.hpp"

namespace nde {

struct Entry {
  enum class Kind { File, Home, Trash, Drive };

  Kind kind = Kind::File;
  // What it is known by, also in another session: the name of a file, or for
  // a place something with a slash, which no file can have in its name.
  std::string key;
  std::filesystem::path path;      // of a disk that isn't mounted: empty
  std::string name;                // to show
  std::vector<std::string> icons;  // names or files, best first
  std::optional<App> app;          // when it is a program's entry we trust
  bool folder = false;
  std::string drive{};  // the id of a disk that can be mounted
  enum class Lock { Absent, Closed, Open } lock = Lock::Absent;  // of an encrypted disk

  bool is_file() const { return kind == Kind::File; }
  bool is_away() const { return kind == Kind::Drive && path.empty(); }
};

// As xdg-user-dirs has it. Nothing when the user has set none, which is
// written as the home folder itself.
std::optional<std::filesystem::path> desktop_folder(const std::filesystem::path &user_dirs_file,
                                                    const std::filesystem::path &home);

// Folders first, then by name.
std::vector<Entry> list_files(const std::filesystem::path &folder, const MimeTypes &types,
                              const std::vector<std::filesystem::path> &data_folders,
                              const AppContext &context);

}  // namespace nde
