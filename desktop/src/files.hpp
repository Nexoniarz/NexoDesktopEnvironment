// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The files in the user's desktop folder.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "apps.hpp"
#include "mime.hpp"

namespace nde {

struct Entry {
  std::filesystem::path path;
  std::string name;                // to show
  std::vector<std::string> icons;  // names or files, best first
  std::optional<App> app;          // when it is a program's entry we trust
  bool folder = false;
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
