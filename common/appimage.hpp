// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// AppImages: whole programs in one file. They are to be used like the other
// programs, and not like archives. No toolkit in here.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "apps.hpp"

namespace nde {

constexpr const char *kAppImageType = "application/vnd.appimage";

// By what is in the file: the mark of AppImages, or a program whose name ends so.
bool is_appimage(const std::filesystem::path &file);
bool may_run(const std::filesystem::path &file);  // the user has allowed it
bool allow_to_run(const std::filesystem::path &file);

// How it is started. Systems without the usual folders for libraries have "appimage-run" for that.
std::vector<std::string> appimage_command(const std::filesystem::path &file);

// Where in the file its folder begins, packed as SquashFS; nothing for other kinds and broken files.
std::optional<std::uint64_t> packed_folder(const std::filesystem::path &file);

// The entry that puts it among the programs, in the user's own folder for them.
std::filesystem::path entry_of_appimage(const std::filesystem::path &file);
// Its text. `inside`: what its own entry says, where that is known; `icon` a file, or empty.
// Nothing for a path that can't be written into an entry.
std::optional<std::string> appimage_entry(const std::filesystem::path &file, const std::optional<App> &inside, const std::filesystem::path &icon);

// Of a folder that was unpacked from one: the entry, and the largest picture for it, never one outside of the folder.
struct Unpacked {
  std::optional<App> app;
  std::filesystem::path icon;
};
Unpacked look_into(const std::filesystem::path &folder, const AppContext &context);

}  // namespace nde
