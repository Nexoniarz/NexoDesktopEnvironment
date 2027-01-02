// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What kind of file something is, by its name (Shared MIME-info Database).
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

class MimeTypes {
 public:
  // The data folders in order: what comes first wins.
  void load(const std::vector<std::filesystem::path> &folders);

  // "text/x-python", "inode/directory"; something is always found.
  std::string type_of(const std::filesystem::path &file) const;
  // The same by the name alone, for files that are slow to open.
  std::string type_by_name(const std::filesystem::path &file) const;
  // How files of this type end, such as "*.png"; also for "image/*".
  std::vector<std::string> patterns_of(const std::string &type) const;
  // Names for its icon, best first.
  std::vector<std::string> icons_of(const std::string &type) const;
  // For people: "plain text document", in the language of a locale such as
  // "pl_PL.UTF-8"; or the type itself. Reads files: for a few types.
  std::string name_of(const std::string &type, std::string_view locale) const;

 private:
  struct Glob {
    int weight = 0;
    std::string type;
  };
  std::string by_name(const std::string &name) const;

  std::vector<std::filesystem::path> folders_;
  std::map<std::string, Glob> endings_, names_;  // ".tar.gz", "makefile"; lower case
  std::map<std::string, std::string> generic_icons_;
};

}  // namespace nde
