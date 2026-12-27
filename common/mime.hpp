// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What kind of file something is, by its name (Shared MIME-info Database).
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace nde {

class MimeTypes {
 public:
  // The data folders in order: what comes first wins.
  void load(const std::vector<std::filesystem::path> &folders);

  // "text/x-python", "inode/directory"; something is always found.
  std::string type_of(const std::filesystem::path &file) const;
  // Names for its icon, best first.
  std::vector<std::string> icons_of(const std::string &type) const;

 private:
  struct Glob {
    int weight = 0;
    std::string type;
  };
  std::string by_name(const std::string &name) const;

  std::map<std::string, Glob> endings_, names_;  // ".tar.gz", "makefile"; lower case
  std::map<std::string, std::string> generic_icons_;
};

}  // namespace nde
