// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What is in a folder, or in the trash. No toolkit in here.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mime.hpp"

namespace nexo {

struct Item {
  std::filesystem::path path;
  std::string name;  // to show
  std::string type;  // "image/png"
  std::uint64_t size = 0;
  std::int64_t time = 0;  // of the last change; in the trash when it was thrown away
  bool folder = false, link = false, hidden = false;
  std::string address;             // of a place in the network; then the path is no path
  std::filesystem::path original;  // in the trash: where it was
  std::string note{};              // a second line under its name, such as the folder it was found in
  double used = -1;                // of a disk: how full it is, up to 1
  bool operator==(const Item &) const = default;
};

struct Listing {
  std::vector<Item> items;
  std::uint64_t free = 0;  // room on this disk
  int error = 0;  // an errno when it can't be read
};

Listing list_folder(const std::filesystem::path &folder, const nde::MimeTypes &types, bool look_inside = true);
// One file or folder by its path; errno tells when there is none.
std::optional<Item> read_one(const std::filesystem::path &path, const nde::MimeTypes &types);
// `trashes`: that of the user, and those on other disks.
Listing list_trash(const std::vector<std::filesystem::path> &trashes, const nde::MimeTypes &types);
// Everything below a folder, but not in it, whose name has `wanted`, which is
// as `simple` makes it. Stops when told, or when there are very many.
std::vector<Item> find_below(const std::filesystem::path &folder, const std::string &wanted, bool hidden,
                             const std::function<std::string(const std::string &)> &simple,
                             const nde::MimeTypes &types, const std::atomic<bool> &stop);

enum class Sort { Name, Size, Type, Time };
// Numbers in names count as numbers: "2" before "10".
void sort_items(std::vector<Item> &items, Sort by, bool backwards, bool folders_first = true);
int compare_names(const std::string &a, const std::string &b);

// The folders of the user that exist, such as Documents and Music, as
// xdg-user-dirs has them.
struct UserFolder {
  std::string_view kind;  // "DOCUMENTS"
  std::filesystem::path path;
};
std::vector<UserFolder> user_folders(const std::filesystem::path &user_dirs_file,
                                     const std::filesystem::path &home);

}  // namespace nexo
