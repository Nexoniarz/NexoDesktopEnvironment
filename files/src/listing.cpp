// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "listing.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <system_error>

#include "file_work.hpp"
#include "lines.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMostItems = 500'000;  // far beyond what one looks through

bool read_item(Item &item, const nde::MimeTypes &types, bool look_inside) {
  struct stat info {};
  if (lstat(item.path.c_str(), &info) != 0) return false;  // it has just gone
  item.link = S_ISLNK(info.st_mode);
  // Of what a link leads to, if that is there.
  if (struct stat target {}; item.link && stat(item.path.c_str(), &target) == 0) info = target;
  item.folder = S_ISDIR(info.st_mode);
  item.size = S_ISREG(info.st_mode) ? static_cast<std::uint64_t>(info.st_size) : 0;
  item.time = static_cast<std::int64_t>(info.st_mtime);
  item.type = item.folder ? "inode/directory" : look_inside ? types.type_of(item.path) : types.type_by_name(item.path);
  return true;
}

bool is_hidden(const std::string &name) { return name.starts_with('.') || name.ends_with('~'); }

bool is_digit(char c) { return c >= '0' && c <= '9'; }

// The digits, or what is none, from there on.
std::string_view run_at(std::string_view text, std::size_t from) {
  std::size_t end = from;
  while (end < text.size() && is_digit(text[end]) == is_digit(text[from])) ++end;
  return text.substr(from, end - from);
}

int compare_numbers(std::string_view a, std::string_view b) {
  const auto plain = [](std::string_view n) { return n.substr(std::min(n.find_first_not_of('0'), n.size())); };
  const std::string_view x = plain(a), y = plain(b);
  if (x.size() != y.size()) return x.size() < y.size() ? -1 : 1;
  return x.compare(y);
}

// "2026-12-27T21:40:00", local time; 0 if it is something else
std::int64_t time_of(const std::string &date) {
  std::tm local{};
  const char *end = strptime(date.c_str(), "%Y-%m-%dT%H:%M:%S", &local);
  if (!end || *end) return 0;
  local.tm_isdst = -1;
  return std::max<std::int64_t>(std::mktime(&local), 0);
}

}  // namespace

Listing list_folder(const fs::path &folder, const nde::MimeTypes &types, bool look_inside) {
  Listing out;
  std::error_code error;
  if (const fs::space_info space = fs::space(folder, error); !error) out.free = space.available;
  error.clear();
  for (fs::directory_iterator it(folder, error); !error && it != fs::directory_iterator(); it.increment(error)) {
    Item item;
    item.path = it->path();
    item.name = item.path.filename().string();
    item.hidden = is_hidden(item.name);
    if (read_item(item, types, look_inside)) out.items.push_back(std::move(item));
    if (out.items.size() >= kMostItems) break;
  }
  out.error = error.value();
  return out;
}

std::optional<Item> read_one(const fs::path &path, const nde::MimeTypes &types) {
  Item item;
  item.path = path;
  item.name = path.has_filename() ? path.filename().string() : path.string();
  return read_item(item, types, true) ? std::optional(std::move(item)) : std::nullopt;
}

Listing list_trash(const std::vector<fs::path> &trashes, const nde::MimeTypes &types) {
  Listing out;
  for (const fs::path &trash : trashes) {
    std::error_code error;
    if (!fs::exists(trash / "files", error)) continue;  // nothing has been thrown away yet
    Listing one = list_folder(trash / "files", types);
    if (one.error && !out.error) out.error = one.error;
    for (Item &item : one.items) {
      item.hidden = false;
      nde::read_lines(nde::trash_note(item.path), [&item](std::string_view name, const std::string &value) {
        if (name == "DeletionDate") item.time = time_of(value);
      });
      item.original = nde::original_place(item.path);
      if (!item.original.empty()) item.name = item.original.filename().string();
      out.items.push_back(std::move(item));
    }
  }
  return out;
}

std::vector<Item> find_below(const fs::path &folder, const std::string &wanted, bool hidden,
                             const std::function<std::string(const std::string &)> &simple,
                             const nde::MimeTypes &types, const std::atomic<bool> &stop) {
  constexpr std::size_t kMost = 2000;  // more than one looks through; then a longer word is better
  std::vector<Item> out;
  std::error_code error;
  constexpr auto kSkip = fs::directory_options::skip_permission_denied;
  for (fs::recursive_directory_iterator it(folder, kSkip, error);
       !error && it != fs::recursive_directory_iterator() && !stop && out.size() < kMost; it.increment(error)) {
    const std::string name = it->path().filename().string();
    if (!hidden && is_hidden(name)) {
      it.disable_recursion_pending();
      continue;
    }
    if (it.depth() == 0 || simple(name).find(wanted) == std::string::npos) continue;
    Item item;
    item.path = it->path();
    item.name = name;
    item.hidden = is_hidden(name);
    item.note = item.path.parent_path().lexically_relative(folder).string();
    if (read_item(item, types, true)) out.push_back(std::move(item));
  }
  return out;
}

int compare_names(const std::string &a, const std::string &b) {
  std::size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    const std::string_view x = run_at(a, i), y = run_at(b, j);
    const int order = is_digit(a[i]) && is_digit(b[j]) ? compare_numbers(x, y)
                                                       : std::strcoll(std::string(x).c_str(), std::string(y).c_str());
    if (order != 0) return order;
    i += x.size();
    j += y.size();
  }
  if (i < a.size() || j < b.size()) return i < a.size() ? 1 : -1;
  return a.compare(b);  // "a1" and "a01"
}

void sort_items(std::vector<Item> &items, Sort by, bool backwards, bool folders_first) {
  const auto order = [by](const Item &a, const Item &b) {
    int out = 0;
    if (by == Sort::Size) out = a.size < b.size ? -1 : a.size > b.size;
    if (by == Sort::Time) out = a.time < b.time ? -1 : a.time > b.time;
    if (by == Sort::Type) out = a.type.compare(b.type);
    if (out == 0) out = compare_names(a.name, b.name);
    return out != 0 ? out : a.path.compare(b.path);
  };
  std::ranges::sort(items, [&order, backwards, folders_first](const Item &a, const Item &b) {
    if (folders_first && a.folder != b.folder) return a.folder;
    return backwards ? order(b, a) < 0 : order(a, b) < 0;
  });
}

std::vector<UserFolder> user_folders(const fs::path &user_dirs_file, const fs::path &home) {
  static constexpr std::array<std::string_view, 6> kKinds{"DESKTOP", "DOCUMENTS", "DOWNLOAD",
                                                          "MUSIC", "PICTURES", "VIDEOS"};
  std::vector<UserFolder> out;
  nde::read_lines(user_dirs_file, [&](std::string_view name, const std::string &value) {
    constexpr std::string_view kStart = "XDG_", kEnd = "_DIR", kHome = "$HOME/";
    if (!name.starts_with(kStart) || !name.ends_with(kEnd) || value.size() < 2 || value.front() != '"' ||
        value.back() != '"')
      return;
    const std::string_view kind = name.substr(kStart.size(), name.size() - kStart.size() - kEnd.size());
    const auto known = std::ranges::find(kKinds, kind);
    if (known == kKinds.end()) return;
    const std::string text = value.substr(1, value.size() - 2);
    fs::path path = text.starts_with(kHome) ? home / text.substr(kHome.size()) : fs::path(text);
    path = path.lexically_normal();
    if (!path.has_filename()) path = path.parent_path();
    std::error_code error;
    if (!path.is_absolute() || path == home || !fs::is_directory(path, error)) return;
    out.push_back({*known, path});
  });
  std::ranges::sort(out, {}, [](const UserFolder &f) { return std::ranges::find(kKinds, f.kind); });
  return out;
}

}  // namespace nexo
