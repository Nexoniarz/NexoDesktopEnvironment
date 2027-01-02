// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "program_entry.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "entries.hpp"
#include "file_work.hpp"
#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kEntry = "Desktop Entry";
constexpr std::string_view kChanged = "X-NDE-Changed";  // the keys, each with a semicolon after it
constexpr std::string_view kOwn = "X-NDE-Own";          // what was there before is kept in kept_file()
constexpr std::string_view kStart = "nexo-program-", kBookmark = "nexo-bookmark-", kEnd = ".desktop";
constexpr int kMost = 1000;
// Those a user can change. Others in the list of a damaged file are left alone.
constexpr std::array<std::string_view, 7> kKeys{"Name", "Comment", "Icon", "Exec", "Path", "Terminal", "NoDisplay"};

std::string content(const fs::path &file) {
  constexpr std::uintmax_t kMostBytes = 1 << 20;
  std::error_code error;
  const auto size = fs::file_size(file, error);
  if (error || size > kMostBytes) return {};
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::string_view trim(std::string_view s) {
  constexpr std::string_view kSpace = " \t\r";
  const auto first = s.find_first_not_of(kSpace);
  return first == std::string_view::npos ? std::string_view() : s.substr(first, s.find_last_not_of(kSpace) - first + 1);
}

// Calls `each` with the lines of the entry itself, not of its actions; true for those to keep.
template <class Each>
std::string filtered(std::string_view text, const Each &each) {
  std::string out;
  bool inside = false;
  while (!text.empty()) {
    const auto end = text.find('\n');
    const std::string_view line = text.substr(0, end), bare = trim(line);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (bare.starts_with('[')) inside = bare.size() > 2 && bare.back() == ']' && bare.substr(1, bare.size() - 2) == kEntry;
    const auto equals = bare.find('=');
    const bool pair = inside && !bare.starts_with('[') && !bare.starts_with('#') && equals != std::string_view::npos;
    if (!pair || each(trim(bare.substr(0, equals)), trim(bare.substr(equals + 1)))) out.append(line).append("\n");
  }
  return out;
}

std::optional<std::string> raw_value(std::string_view text, std::string_view wanted) {
  std::optional<std::string> out;
  filtered(text, [&](std::string_view key, std::string_view value) {
    if (key == wanted && !out) out = value;  // the first one, as parse_app() has it
    return true;
  });
  return out;
}

// What the user has written is the same in every language.
std::string without_translations(std::string_view text, std::string_view wanted) {
  return filtered(text, [&](std::string_view key, std::string_view) {
    return !(key.size() > wanted.size() && key.starts_with(wanted) && key[wanted.size()] == '[');
  });
}

std::string with_value(std::string_view text, std::string_view key, const std::optional<std::string> &value) {
  return with_key(without_translations(text, key), kEntry, key, value);
}

std::string escaped(const std::string &value) {
  std::string out;
  for (const char ch : value) {
    if (ch == '\\') out += "\\\\";
    else out += static_cast<unsigned char>(ch) < ' ' || ch == '\x7f' ? ' ' : ch;
  }
  return std::string(trim(out));
}

std::vector<std::pair<std::string_view, std::string>> values_of(const ProgramFields &f) {
  const auto word = [](bool on) { return std::string(on ? "true" : "false"); };
  return {{"Name", escaped(f.name)}, {"Comment", escaped(f.comment)}, {"Icon", escaped(f.icon)}, {"Exec", escaped(f.exec)},
          {"Path", escaped(f.folder)}, {"Terminal", word(f.terminal)}, {"NoDisplay", word(!f.listed)}};
}

fs::path own_entries() { return data_folders().front() / "applications"; }
fs::path own_pictures() { return data_folders().front() / "icons" / "nexo-programs"; }
fs::path kept_file(const std::string &id) { return data_folders().front() / "nexo" / "programs" / id; }

bool is_inside(const fs::path &file, const fs::path &folder) { return std::ranges::mismatch(folder, file).in1 == folder.end(); }
bool is_file_name(const std::string &id) { return !id.empty() && id != "." && id != ".." && id.find('/') == std::string::npos; }

// Where the changes go: an entry of the user's own may be in a folder below.
fs::path file_to_write(const App &app) { return is_inside(app.file, own_entries()) ? fs::path(app.file) : own_entries() / app.id; }

// The file with what was there before the changes.
fs::path former_file(const App &app) {
  if (!app.original.empty()) return app.original;
  return app.changed ? kept_file(app.id) : fs::path(app.file);
}

bool save(const fs::path &file, const std::string &text) {
  std::error_code error;
  fs::create_directories(file.parent_path(), error);
  return !error && write_file(file, text);
}

}  // namespace

ProgramFields fields_of(const App &app) {
  return {.name = app.name, .comment = app.comment, .icon = app.icon, .exec = app.exec, .folder = app.folder,
          .terminal = app.terminal, .listed = !app.no_display};
}

ProgramFields former_fields(const App &app, const AppContext &context) {
  const auto former = parse_app(content(former_file(app)), app.id, app.file, context);
  return fields_of(former && !former->command.empty() ? *former : app);
}

bool is_own_program(const std::string &id) {
  return is_file_name(id) && id.ends_with(kEnd) && (id.starts_with(kStart) || id.starts_with(kBookmark));
}

std::optional<ChangedKeys> changed_keys(std::string_view text) {
  const auto list = raw_value(text, kChanged);
  if (!list) return std::nullopt;
  ChangedKeys out;
  std::string_view rest = *list;
  while (!rest.empty()) {
    const auto end = rest.find(';');
    const std::string_view key = rest.substr(0, end);
    if (std::ranges::find(kKeys, key) != kKeys.end()) out.keys.emplace_back(key);
    rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
  }
  out.own = raw_value(text, kOwn) == "true";
  return out;
}

std::string with_changes(std::string_view system, std::string_view changed) {
  std::string out(system);
  const auto keys = changed_keys(changed);
  if (!keys) return out;
  for (const std::string &key : keys->keys) out = with_value(out, key, raw_value(changed, key));
  return with_key(out, kEntry, kChanged, raw_value(changed, kChanged));
}

bool save_program(const App &app, const ProgramFields &wanted, const AppContext &context) {
  if (!is_file_name(app.id)) return false;
  const fs::path to = file_to_write(app);
  const auto values = values_of(wanted);
  if (is_own_program(app.id)) {
    std::string text = content(to);
    if (text.empty()) return false;
    for (const auto &[key, value] : values) text = with_value(text, key, value);
    return save(to, text);
  }
  std::string text = content(former_file(app));
  if (text.empty()) return false;
  const auto before = values_of(former_fields(app, context));
  std::string changed;
  for (std::size_t i = 0; i < values.size(); ++i) {
    if (values[i].second == before[i].second) continue;
    changed += std::string(values[i].first) + ";";
    text = with_value(text, values[i].first, values[i].second);
  }
  if (changed.empty()) return !app.changed || restore_program(app);
  text = with_key(text, kEntry, kChanged, changed);

  // An entry of the user's own goes aside, and comes back if the new one can't be written.
  std::error_code error;
  const bool own = app.changed ? app.original.empty() : is_inside(app.file, own_entries());
  const fs::path kept = kept_file(app.id);
  const bool put_aside = own && !app.changed;
  if (own) text = with_key(text, kEntry, kOwn, "true");
  if (put_aside) {
    fs::create_directories(kept.parent_path(), error);
    if (!error) fs::rename(to, kept, error);
    if (error) return false;
  }
  if (save(to, text)) return true;
  if (put_aside) fs::rename(kept, to, error);
  return false;
}

bool restore_program(const App &app) {
  if (!app.changed || !is_file_name(app.id)) return false;
  std::error_code error;
  const fs::path file = file_to_write(app);
  if (!app.original.empty()) return fs::remove(file, error) && !error;
  const fs::path kept = kept_file(app.id);
  if (!fs::exists(fs::symlink_status(kept, error))) return false;  // rather a changed one than none
  fs::rename(kept, file, error);
  return !error;
}

bool delete_program(const App &app) {
  std::error_code error;
  return is_own_program(app.id) && fs::remove(own_entries() / app.id, error) && !error;
}

std::optional<std::string> add_program(const ProgramFields &fields) {
  std::error_code error;
  fs::create_directories(own_entries(), error);
  std::string text = "[Desktop Entry]\nType=Application\n";
  for (const auto &[key, value] : values_of(fields))
    if (!value.empty()) text += std::string(key) + "=" + value + "\n";
  for (int i = 1; i <= kMost; ++i) {
    std::string id = std::string(kStart) + std::to_string(i) + std::string(kEnd);
    if (fs::exists(own_entries() / id, error) || error) continue;
    if (!save(own_entries() / id, text)) return std::nullopt;
    return id;
  }
  return std::nullopt;
}

std::optional<fs::path> keep_picture(const fs::path &file) {
  std::error_code error;
  fs::create_directories(own_pictures(), error);
  // Another name for each: pictures are kept in memory by their files.
  const fs::path copy = own_pictures() / free_name(own_pictures(), file.filename().string());
  if (error || !fs::copy_file(file, copy, error) || error) return std::nullopt;
  return copy;
}

void forget_picture(const std::string &icon) {
  const fs::path file = icon;
  std::error_code error;
  if (file.is_absolute() && file.parent_path() == own_pictures()) fs::remove(file, error);  // one that stays takes room, no more
}

std::optional<std::string> quoted_command(const fs::path &file) {
  std::string out = "\"";
  for (const char ch : file.string()) {
    if (static_cast<unsigned char>(ch) < ' ' || ch == '\x7f') return std::nullopt;
    if (ch == '"' || ch == '\\' || ch == '`' || ch == '$') out += '\\';
    out += ch;
    if (ch == '%') out += ch;  // which begins a code
  }
  return out + "\"";
}

}  // namespace nde
