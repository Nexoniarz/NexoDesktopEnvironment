// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The user's own styles: theme files of NTK (ID.theme.json) in the folder where
// every program with NTK looks for them.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace nde {

// $XDG_DATA_HOME/ntk/themes; empty without a home directory.
std::filesystem::path own_styles_folder();

// What NTK can take as an id, made of a file's name: "My Theme.theme.json" is "my-theme".
std::string style_id(std::string_view file_name);

struct AddedStyle {
  std::string id;       // it can be used by this name now
  std::string trouble;  // for people, with what NTK says about the file; empty if all went well
};
// Copies the file into `folder` if NTK can use it. One that has another content
// under the same name stays; the new one gets a number.
AddedStyle add_style(const std::filesystem::path &file, const std::filesystem::path &folder);

// Only a file that is in `folder` itself. False if it is still there.
bool remove_style(const std::filesystem::path &file, const std::filesystem::path &folder);

}  // namespace nde
