// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "entries.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>

#include "apps.hpp"
#include "lines.hpp"

namespace nde {

namespace {

namespace fs = std::filesystem;
constexpr std::string_view kEntry = "Desktop Entry";

std::string content(const fs::path &file) {
  constexpr std::uintmax_t kMost = 1 << 20;
  std::error_code error;
  const auto size = fs::file_size(file, error);
  if (error || size > kMost) return {};
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::string_view trim(std::string_view s) {
  constexpr std::string_view kSpace = " \t\r";
  const auto first = s.find_first_not_of(kSpace);
  return first == std::string_view::npos ? std::string_view() : s.substr(first, s.find_last_not_of(kSpace) - first + 1);
}

// The one that counts: the first folder with this name.
fs::path entry_file(const std::string &id) {
  std::error_code error;
  for (const fs::path &folder : config_folders())
    if (const fs::path file = folder / "autostart" / id; fs::is_regular_file(file, error)) return file;
  return {};
}

bool is_file_name(const std::string &id) {
  return !id.empty() && id != "." && id != ".." && id.find('/') == std::string::npos;
}

// Where the user's own files are.
fs::path own_folder() {
  const std::vector<fs::path> folders = config_folders();
  return folders.empty() ? fs::path() : folders.front();
}

// Something is there that we couldn't read, and must not write over.
bool lost(const fs::path &file, const std::string &read) {
  std::error_code error;
  if (!read.empty() || !fs::exists(file, error)) return false;
  const auto size = fs::file_size(file, error);
  return error || size > 0;
}

bool save(const fs::path &file, const std::string &text) {
  std::error_code error;
  fs::create_directories(file.parent_path(), error);
  return !error && write_file(file, text);
}

}  // namespace

std::string with_key(std::string_view text, std::string_view group, std::string_view key,
                     const std::optional<std::string> &value) {
  std::string out;
  bool inside = false, done = !value;
  const std::string line_wanted = value ? std::string(key) + "=" + *value + "\n" : std::string();
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    const std::string_view line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    const std::string_view bare = trim(line);
    if (bare.starts_with('[')) {
      inside = bare.size() > 2 && bare.back() == ']' && bare.substr(1, bare.size() - 2) == group;
      out.append(line).append("\n");
      if (inside && !done) {
        out += line_wanted;
        done = true;
      }
      continue;
    }
    const std::size_t equals = bare.find('=');
    if (inside && equals != std::string_view::npos && !bare.starts_with('#') && trim(bare.substr(0, equals)) == key)
      continue;  // the old one
    out.append(line).append("\n");
  }
  if (!done) out += (out.empty() ? "[" : "\n[") + std::string(group) + "]\n" + line_wanted;
  return out;
}

std::optional<std::string> read_key(const fs::path &file, std::string_view group, std::string_view key) {
  const std::string all = content(file);
  std::string_view text = all;
  std::optional<std::string> out;  // the last one, as programs read it
  bool inside = false;
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    const std::string_view line = trim(text.substr(0, end));
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (line.starts_with('[')) inside = line.size() > 2 && line.back() == ']' && line.substr(1, line.size() - 2) == group;
    const std::size_t equals = line.find('=');
    if (inside && !line.starts_with('#') && equals != std::string_view::npos && trim(line.substr(0, equals)) == key)
      out = trim(line.substr(equals + 1));
  }
  return out;
}

bool save_key(const fs::path &file, std::string_view group, std::string_view key, const std::optional<std::string> &value) {
  const std::string text = content(file);
  return !lost(file, text) && save(file, with_key(text, group, key, value));
}

bool set_terminal_app(const std::string &id) {
  const std::filesystem::path file = config_folders().front() / "xdg-terminals.list";
  std::string text = id + "\n";  // what was there before comes after it
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);)
    if (line != id) text += line + "\n";
  return write_file(file, text);
}

bool set_default_app(const std::vector<std::string> &types, const std::string &id) {
  const fs::path folder = own_folder();
  if (folder.empty()) return false;
  const fs::path file = folder / "mimeapps.list";
  std::string text = content(file);
  if (lost(file, text)) return false;
  for (const std::string &type : types) text = with_key(text, "Default Applications", type, id + ";");
  return save(file, text);
}

std::vector<StartEntry> start_entries(const AppContext &context) {
  std::vector<StartEntry> out;
  std::set<std::string> seen;
  for (const fs::path &folder : config_folders()) {
    std::error_code error;
    for (fs::directory_iterator it(folder / "autostart", error); !error && it != fs::directory_iterator();
         it.increment(error)) {
      const std::string id = it->path().filename().string();
      if (it->path().extension() != ".desktop" || !seen.insert(id).second) continue;
      const std::string text = content(it->path());
      const auto now = parse_app(text, id, it->path().string(), context);
      // What is switched off still has a name.
      const std::string bare = with_key(with_key(text, kEntry, "Hidden", std::nullopt), kEntry,
                                        "X-GNOME-Autostart-enabled", std::nullopt);
      auto app = parse_app(bare, id, it->path().string(), context);
      if (!app || !app->for_us || app->command.empty()) continue;
      const bool on = now && now->autostart && !now->command.empty();
      out.push_back({std::move(*app), on});
    }
  }
  std::ranges::sort(out, {}, [](const StartEntry &e) { return e.app.name; });
  return out;
}

bool set_start_entry(const std::string &id, bool on) {
  if (!is_file_name(id)) return false;
  const fs::path from = entry_file(id), folder = own_folder();
  if (from.empty() || folder.empty()) return false;
  std::string text = with_key(content(from), kEntry, "X-GNOME-Autostart-enabled", std::nullopt);
  text = with_key(text, kEntry, "Hidden", on ? std::nullopt : std::optional<std::string>("true"));
  return save(folder / "autostart" / id, text);
}

bool add_start_entry(const App &app) {
  const fs::path folder = own_folder();
  const std::string text = content(app.file);
  if (!is_file_name(app.id) || folder.empty() || text.empty()) return false;
  return save(folder / "autostart" / app.id, text);
}

}  // namespace nde
