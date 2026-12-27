// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The programs the user keeps on the taskbar: taskbar.conf in the "nexo" folder
// of the user's configuration, with one line "pinned=ID.desktop" for each.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace nde {

class Pins {
 public:
  explicit Pins(std::filesystem::path file) : file_(std::move(file)) {}

  // False if there is no file yet, so the caller can choose the first ones.
  bool load();
  // Both write the file; false if that failed.
  bool set(std::vector<std::string> ids);
  bool toggle(const std::string &id);

  const std::vector<std::string> &ids() const { return ids_; }
  bool contains(const std::string &id) const;

 private:
  std::filesystem::path file_;
  std::vector<std::string> ids_;
};

}  // namespace nde
