// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pictures to choose a background from, and which one comes next.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace nde {

// PNG and JPEG files in this folder and, up to two deep, those below; by name.
std::vector<std::filesystem::path> pictures_in(const std::filesystem::path &folder, std::size_t most = 500);

struct PictureFolder {
  enum class Kind { Own, Pictures, System, Other } kind;
  std::filesystem::path folder;
};
// Where pictures usually are, if there are any: those the user has added, their
// own pictures, and the ones that came with the system.
std::vector<PictureFolder> picture_folders();
std::filesystem::path pictures_folder();  // of the user, as xdg-user-dirs has it; empty without a home
std::filesystem::path own_backgrounds();  // where added ones go

// The one after `current`; in no order with `shuffled`, by `chance`. Never the
// same again unless there is only one; empty if there is none.
std::filesystem::path next_picture(const std::vector<std::filesystem::path> &all, const std::filesystem::path &current, bool shuffled,
                                   std::uint32_t chance);

// Pictures of single monitors, or their colour profiles, as one setting: "DP-1=/a%20b;HDMI-1=/c".
std::map<std::string, std::string> read_monitor_files(const std::string &text);
std::string monitor_files_text(const std::map<std::string, std::string> &pictures);

}  // namespace nde
