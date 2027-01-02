// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "files.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>

#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMostEntries = 1000;  // more than any screen shows

// An entry can carry any name and picture and run anything, so a downloaded
// one stays a file until the user has made it executable.
bool trusted(const fs::path &file, const std::vector<fs::path> &data_folders) {
  std::error_code error;
  const fs::path target = fs::canonical(file, error);
  if (error) return false;
  if ((fs::status(target, error).permissions() & fs::perms::owner_exec) != fs::perms::none)
    return true;
  return std::ranges::any_of(data_folders, [&](const fs::path &folder) {
    const fs::path base = fs::canonical(folder / "applications", error);
    return !error && std::mismatch(base.begin(), base.end(), target.begin(), target.end()).first ==
                         base.end();
  });
}

std::optional<App> read_entry(const fs::path &file, const AppContext &context) {
  constexpr std::uintmax_t kMost = 1024 * 1024;
  std::error_code error;
  if (!fs::is_regular_file(file, error) || fs::file_size(file, error) > kMost || error)
    return std::nullopt;
  std::ifstream in(file, std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(in), {}};
  auto app = parse_app(text, file.filename().string(), file.string(), context);
  return app && !app->command.empty() ? app : std::nullopt;
}

}  // namespace

std::optional<fs::path> desktop_folder(const fs::path &user_dirs_file, const fs::path &home) {
  fs::path folder = home / "Desktop";
  read_lines(user_dirs_file, [&](std::string_view name, const std::string &value) {
    if (name != "XDG_DESKTOP_DIR" || value.size() < 2 || value.front() != '"' || value.back() != '"')
      return;
    const std::string text = value.substr(1, value.size() - 2);
    constexpr std::string_view kHome = "$HOME";
    if (text == kHome || text.starts_with("$HOME/"))
      folder = home / fs::path(text.substr(std::min(text.size(), kHome.size() + 1)));
    else if (text.starts_with('/')) folder = text;
  });
  folder = folder.lexically_normal();
  if (!folder.has_filename()) folder = folder.parent_path();  // "x/" is "x"
  if (folder == home.lexically_normal()) return std::nullopt;
  return folder;
}

std::vector<Entry> list_files(const fs::path &folder, const MimeTypes &types,
                              const std::vector<fs::path> &data_folders, const AppContext &context) {
  std::vector<Entry> out;
  std::error_code error;
  for (fs::directory_iterator it(folder, error);
       !error && it != fs::directory_iterator() && out.size() < kMostEntries; it.increment(error)) {
    Entry entry;
    entry.path = it->path();
    entry.key = entry.name = entry.path.filename().string();
    if (entry.name.starts_with('.') || entry.name.ends_with('~')) continue;
    if (entry.path.extension() == ".desktop" && trusted(entry.path, data_folders))
      entry.app = read_entry(entry.path, context);
    if (entry.app) {
      entry.name = entry.app->name;
      entry.icons = {entry.app->icon, "application-x-executable"};
    } else {
      const std::string type = types.type_of(entry.path);
      entry.folder = type == "inode/directory";
      entry.icons = types.icons_of(type);
    }
    out.push_back(std::move(entry));
  }
  std::ranges::sort(out, [](const Entry &a, const Entry &b) {
    if (a.folder != b.folder) return a.folder;
    const int order = std::strcoll(a.name.c_str(), b.name.c_str());
    return order != 0 ? order < 0 : a.path < b.path;
  });
  return out;
}

}  // namespace nde
