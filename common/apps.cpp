// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "apps.hpp"

#include "file_work.hpp"
#include "program_entry.hpp"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <sstream>
#include <system_error>

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::uintmax_t kMaxFile = 1024 * 1024;  // translated ones are some 50 KiB
constexpr std::size_t kMaxNesting = 8;            // of folders in "applications"

std::string lower(std::string s) {
  for (char &ch : s)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  return s;
}

std::string_view trim(std::string_view s) {
  const auto first = s.find_first_not_of(" \t\r");
  if (first == std::string_view::npos) return {};
  return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

std::vector<std::string> split(std::string_view s, char separator) {
  std::vector<std::string> out;
  while (!s.empty()) {
    const auto end = s.find(separator);
    if (end != 0) out.emplace_back(s.substr(0, end));
    if (end == std::string_view::npos) break;
    s.remove_prefix(end + 1);
  }
  return out;
}

// The escapes all values may have. Unknown ones stay, Exec has its own.
std::string unescape(std::string_view s) {
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '\\' || i + 1 == s.size()) {
      out += s[i];
      continue;
    }
    switch (s[++i]) {
      case 's': out += ' '; break;
      case 'n': out += '\n'; break;
      case 't': out += '\t'; break;
      case 'r': out += '\r'; break;
      case '\\': out += '\\'; break;
      default: out += '\\'; out += s[i];
    }
  }
  return out;
}

// "pl_PL.UTF-8@x" gives pl_PL@x, pl_PL, pl@x, pl: best first.
std::vector<std::string> locale_names(const std::string &locale) {
  std::string base = locale, modifier;
  if (const auto at = base.find('@'); at != std::string::npos) {
    modifier = base.substr(at);
    base.resize(at);
  }
  base = base.substr(0, base.find('.'));
  const std::string language = base.substr(0, base.find('_'));
  std::vector<std::string> out;
  for (const std::string &name : {base + modifier, base, language + modifier, language})
    if (!name.empty() && std::ranges::find(out, name) == out.end()) out.push_back(name);
  return out;
}

using Group = std::map<std::string, std::string, std::less<>>;

// The keys of one group of an ini-like file.
Group read_group(std::string_view text, std::string_view group) {
  Group out;
  bool inside = false;
  while (!text.empty()) {
    const auto end = text.find('\n');
    const std::string_view line = trim(text.substr(0, end));
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (line.empty() || line[0] == '#') continue;
    if (line[0] == '[') {
      inside = line.size() > 2 && line.back() == ']' && line.substr(1, line.size() - 2) == group;
      continue;
    }
    const auto equals = line.find('=');
    if (!inside || equals == std::string_view::npos) continue;
    out.emplace(trim(line.substr(0, equals)), trim(line.substr(equals + 1)));
  }
  return out;
}

std::string value(const Group &group, std::string_view key) {
  const auto it = group.find(key);
  return it == group.end() ? std::string() : unescape(it->second);
}

std::string localized(const Group &group, const std::string &key, const std::string &locale) {
  for (const std::string &name : locale_names(locale))
    if (std::string v = value(group, key + "[" + name + "]"); !v.empty()) return v;
  return value(group, key);
}

bool is_true(const Group &group, std::string_view key) { return value(group, key) == "true"; }

bool runs(const std::string &command, const std::vector<fs::path> &path) {
  if (command.find('/') != std::string::npos) return access(command.c_str(), X_OK) == 0;
  return std::ranges::any_of(
      path, [&](const fs::path &p) { return access((p / command).c_str(), X_OK) == 0; });
}

std::string read_file(const fs::path &file) {
  std::error_code error;
  const auto size = fs::file_size(file, error);
  if (error || size > kMaxFile) return {};
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::vector<fs::path> folders_of(const char *one, const char *home_default, const char *list,
                                 const char *list_default) {
  std::vector<fs::path> out;
  const char *home = std::getenv("HOME");
  if (const char *dir = std::getenv(one); dir && dir[0] == '/') out.emplace_back(dir);
  else if (home) out.push_back(fs::path(home) / home_default);
  const char *rest = std::getenv(list);
  for (const std::string &dir : split(rest && *rest ? rest : list_default, ':'))
    if (dir[0] == '/' && std::ranges::find(out, fs::path(dir)) == out.end()) out.emplace_back(dir);
  return out;
}

const App *lookup(const std::map<std::string, App> &apps,
                  const std::map<std::string, std::string> &index, const std::string &name) {
  const auto it = index.find(name);
  return it == index.end() ? nullptr : &apps.at(it->second);
}

// ".kate-wrapped" is how Nix calls the program behind its wrapper.
std::string unwrapped(std::string name) {
  constexpr std::string_view kWrapped = "-wrapped";
  if (name.starts_with('.') && name.ends_with(kWrapped))
    return name.substr(1, name.size() - 1 - kWrapped.size());
  return name;
}

}  // namespace

AppContext AppContext::from_environment() {
  AppContext c;
  for (const char *name : {"LC_ALL", "LC_MESSAGES", "LANG"})
    if (const char *v = std::getenv(name); v && *v) {
      c.locale = v;
      break;
    }
  const char *desktops = std::getenv("XDG_CURRENT_DESKTOP");
  c.desktops = split(desktops && *desktops ? desktops : "NDE", ':');
  if (const char *path = std::getenv("PATH"))
    for (const std::string &p : split(path, ':')) c.path.emplace_back(p);
  return c;
}

bool has_program(const std::string &command) { return !command.empty() && runs(command, AppContext::from_environment().path); }

namespace {

// "https://nixos.org" or "mailto:…", not a file: those have whole paths here, or no ":" before the first "/".
bool is_address(const std::string &text) {
  const auto colon = text.find(':');
  return colon != std::string::npos && colon > 0 && text.find('/') > colon;
}

}  // namespace

std::vector<std::string> split_command(std::string_view exec, const App &app,
                                       const std::string &file, const std::string &open) {
  std::vector<std::string> out;
  std::string word;
  bool started = false, quoted = false, dropped = false, opened = false;
  const auto finish = [&] {
    // A word that was only "%U" is not an empty argument.
    if (started && !(word.empty() && dropped)) out.push_back(word);
    word.clear();
    started = dropped = false;
  };
  for (std::size_t i = 0; i < exec.size(); ++i) {
    const char ch = exec[i];
    if (ch == '"') {
      quoted = !quoted;
      started = true;
    } else if (ch == '\\' && quoted && i + 1 < exec.size()) {
      word += exec[++i];
    } else if ((ch == ' ' || ch == '\t') && !quoted) {
      finish();
    } else if (ch == '%' && i + 1 < exec.size()) {
      started = true;
      switch (exec[++i]) {
        case '%': word += '%'; break;
        case 'c': word += app.name; break;
        case 'k': word += file; break;
        case 'i':
          if (!app.icon.empty()) {
            out.emplace_back("--icon");
            word += app.icon;
          } else {
            dropped = true;
          }
          break;
        case 'f': case 'F': case 'u': case 'U':
          if (!open.empty()) {
            const bool address = exec[i] == 'u' || exec[i] == 'U';
            word += address && !is_address(open) ? "file://" + escape_path(open) : open;
            opened = true;
            break;
          }
          [[fallthrough]];
        default: dropped = true;  // nothing to open, or an old code
      }
    } else {
      word += ch;
      started = true;
    }
  }
  if (quoted) return {};
  finish();
  if (!open.empty() && !opened && !out.empty()) out.push_back(open);  // most take it
  return out;
}

std::optional<App> parse_app(std::string_view text, const std::string &id,
                             const std::string &file, const AppContext &context) {
  const Group group = read_group(text, "Desktop Entry");
  App app;
  app.id = id;
  if (is_true(group, "Hidden")) {
    app.listed = false;
    return app;
  }
  if (value(group, "Type") != "Application") return std::nullopt;
  app.name = localized(group, "Name", context.locale);
  app.comment = localized(group, "Comment", context.locale);
  if (app.comment.empty()) app.comment = localized(group, "GenericName", context.locale);
  app.icon = localized(group, "Icon", context.locale);
  app.wm_class = value(group, "StartupWMClass");
  app.folder = value(group, "Path");
  app.terminal = is_true(group, "Terminal");
  app.exec = value(group, "Exec");
  app.file = file;
  app.types = split(value(group, "MimeType"), ';');
  app.autostart = value(group, "X-GNOME-Autostart-enabled") != "false";
  app.categories = split(value(group, "Categories"), ';');
  app.command = split_command(app.exec, app, file);
  if (app.name.empty() || app.command.empty()) return std::nullopt;

  for (const std::string &key : split(value(group, "Actions"), ';')) {
    const Group action = read_group(text, "Desktop Action " + key);
    AppAction a{localized(action, "Name", context.locale), {}};
    a.command = split_command(value(action, "Exec"), app, file);
    if (!a.name.empty() && !a.command.empty()) app.actions.push_back(std::move(a));
  }

  const auto for_us = [&](std::string_view key) {
    const auto names = split(value(group, key), ';');
    return std::ranges::find_first_of(names, context.desktops) != names.end();
  };
  const std::string try_exec = value(group, "TryExec");
  app.for_us = !for_us("NotShowIn") && (!group.contains("OnlyShowIn") || for_us("OnlyShowIn")) &&
               (try_exec.empty() || runs(try_exec, context.path));
  app.no_display = is_true(group, "NoDisplay");
  app.listed = app.for_us && !app.no_display;
  app.changed = changed_keys(text).has_value();
  return app;
}

namespace {

// "SteamVR" for a program in ".../steamapps/common/SteamVR/bin"; "" for others.
std::string steam_folder(const App &app) {
  constexpr std::string_view kGames = "/steamapps/common/";
  if (app.command.empty()) return {};
  const std::string &program = app.command.front();
  const auto at = program.find(kGames);
  if (at == std::string::npos) return {};
  const auto start = at + kGames.size();
  return program.substr(start, program.find('/', start) - start);
}

// Those that Steam's programs make for addresses have no icon. The entry of the
// same name has, and so do the others of that game.
void borrow_icons(std::map<std::string, App> &apps) {
  std::map<std::string, std::string> by_name, by_folder;
  for (const auto &[id, app] : apps)
    if (!app.icon.empty()) by_name.try_emplace(app.name, app.icon);
  for (auto &[id, app] : apps) {
    const std::string folder = steam_folder(app);
    if (folder.empty()) continue;
    if (const auto it = by_name.find(app.name); app.icon.empty() && it != by_name.end()) app.icon = it->second;
    if (!app.icon.empty()) by_folder.try_emplace(folder, app.icon);
  }
  for (auto &[id, app] : apps)
    if (const auto it = by_folder.find(steam_folder(app)); app.icon.empty() && it != by_folder.end()) app.icon = it->second;
}

constexpr std::string_view kEnding = ".desktop";

// Calls `each` with the entries below folder/applications.
void walk(const fs::path &folder, const std::function<void(const fs::directory_entry &)> &each) {
  std::error_code error;
  fs::recursive_directory_iterator it(folder / "applications",
                                      fs::directory_options::follow_directory_symlink | fs::directory_options::skip_permission_denied, error);
  for (; !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
    if (it.depth() >= static_cast<int>(kMaxNesting)) it.disable_recursion_pending();
    each(*it);
  }
}

// Other files give another text. Where they come from counts as well: in the
// store of Nix all are from 1970, but a new one is in another place.
std::string stamp_of(const std::vector<fs::path> &folders, const AppContext &context) {
  std::ostringstream out;
  out << context.locale;
  for (const std::string &desktop : context.desktops) out << ':' << desktop;
  const auto add = [&out](const fs::path &path) {
    std::error_code error;
    const auto time = fs::last_write_time(path, error);
    out << '\n' << path.native() << ' ' << (error ? 0 : time.time_since_epoch().count());
  };
  const auto add_folder = [&](const fs::path &folder) {
    std::error_code error;
    add(folder);
    out << ' ' << fs::canonical(folder, error).native();
  };
  for (const fs::path &folder : folders) {
    add_folder(folder / "applications");
    walk(folder, [&add](const fs::directory_entry &entry) { add(entry.path()); });
  }
  for (const fs::path &folder : context.path) add_folder(folder);  // for TryExec
  return out.str();
}

}  // namespace

bool Apps::load(const std::vector<fs::path> &folders, const AppContext &context) {
  std::string stamp = stamp_of(folders, context);
  if (stamp == stamp_) return false;
  stamp_ = std::move(stamp);
  apps_.clear();
  for (auto *index : {&by_class_, &by_id_, &by_short_id_, &by_command_}) index->clear();
  // Entries that the user has changed wait for the one they were made from. Without it the program is gone.
  std::map<std::string, fs::path> waiting;
  for (const fs::path &folder : folders) {
    const fs::path base = folder / "applications";
    walk(folder, [&](const fs::directory_entry &entry) {
      const fs::path &file = entry.path();
      if (file.extension() != kEnding) return;
      std::string id = file.lexically_relative(base).generic_string();
      std::ranges::replace(id, '/', '-');
      if (apps_.contains(id)) return;
      std::string text = read_file(file);
      if (const auto changed = waiting.find(id); changed != waiting.end()) {
        if (changed_keys(text)) return;  // a copy of ours in yet another folder
        auto app = parse_app(with_changes(text, read_file(changed->second)), id, changed->second.string(), context);
        if (!app) return;
        app->original = file.string();
        apps_.emplace(id, std::move(*app));
        return;
      }
      if (const auto keys = changed_keys(text); keys && !keys->own) {
        waiting.emplace(id, file);
        return;
      }
      if (auto app = parse_app(text, id, file.string(), context))
        apps_.emplace(id, std::move(*app));
    });
  }
  borrow_icons(apps_);
  // Listed programs first: helpers often share a command with them.
  for (const bool listed : {true, false})
    for (const auto &[id, app] : apps_) {
      if (app.listed != listed || app.command.empty()) continue;
      const std::string name = lower(id.substr(0, id.size() - kEnding.size()));
      if (!app.wm_class.empty()) by_class_.emplace(lower(app.wm_class), id);
      by_id_.emplace(name, id);
      if (const auto dot = name.rfind('.'); dot != std::string::npos)
        by_short_id_.emplace(name.substr(dot + 1), id);
      // These start other programs, and say nothing about which.
      constexpr std::array<std::string_view, 7> kStarters{"flatpak", "env",    "sh",     "bash",
                                                          "python3", "steam", "wine"};
      const std::string command = lower(fs::path(app.command[0]).filename().string());
      if (std::ranges::find(kStarters, command) == kStarters.end())
        by_command_.emplace(command, id);
    }
  return true;
}

const App *Apps::get(const std::string &id) const {
  const auto it = apps_.find(id);
  return it == apps_.end() || it->second.command.empty() ? nullptr : &it->second;
}

const App *Apps::of_window(const std::vector<std::string> &names) const {
  for (const auto *index : {&by_class_, &by_id_, &by_short_id_, &by_command_})
    for (const std::string &name : names)
      if (!name.empty())
        if (const App *app = lookup(apps_, *index, unwrapped(lower(name)))) return app;
  return nullptr;
}

const App *Apps::with_category(std::string_view category) const {
  for (const auto &[id, app] : apps_)
    if (app.listed && std::ranges::find(app.categories, category) != app.categories.end())
      return &app;
  return nullptr;
}

std::vector<fs::path> data_folders() {
  return folders_of("XDG_DATA_HOME", ".local/share", "XDG_DATA_DIRS",
                    "/usr/local/share:/usr/share");
}

std::vector<fs::path> config_folders() {
  return folders_of("XDG_CONFIG_HOME", ".config", "XDG_CONFIG_DIRS", "/etc/xdg");
}

std::string default_app(std::string_view type, const Apps &apps) {
  std::vector<fs::path> files;
  for (const fs::path &p : config_folders()) files.push_back(p / "mimeapps.list");
  for (const fs::path &p : data_folders()) files.push_back(p / "applications" / "mimeapps.list");
  for (const fs::path &file : files) {
    const Group group = read_group(read_file(file), "Default Applications");
    for (const std::string &id : split(value(group, type), ';'))
      if (apps.get(id)) return id;
  }
  return {};
}

const App *app_for_type(const std::string &type, const Apps &apps) {
  if (const App *app = apps.get(default_app(type, apps))) return app;
  for (const auto &[id, app] : apps.all())
    if (app.listed && std::ranges::find(app.types, type) != app.types.end()) return &app;
  // Every text is plain text as well, as the specification of types has it.
  constexpr std::string_view kPlainText = "text/plain";
  if (type.starts_with("text/") && type != kPlainText)
    return app_for_type(std::string(kPlainText), apps);
  return nullptr;
}

const App *terminal_app(const Apps &apps) {
  for (const fs::path &folder : config_folders()) {
    std::string text = read_file(folder / "xdg-terminals.list");
    for (std::string &line : split(text, '\n')) {
      // An entry may name an action after a colon; "-" and "/" are for other things.
      const std::string id(trim(std::string_view(line).substr(0, line.find(':'))));
      if (const App *app = id.starts_with('#') ? nullptr : apps.get(id)) return app;
    }
  }
  if (const App *own = apps.get("org.nexodesktop.Terminal.desktop")) return own;
  return apps.with_category("TerminalEmulator");
}

std::vector<App> autostart_programs(const std::vector<fs::path> &folders,
                                    const AppContext &context) {
  std::map<std::string, std::optional<App>> found;  // the first folder with a name wins
  for (const fs::path &folder : folders) {
    std::error_code error;
    for (fs::directory_iterator it(folder / "autostart", error);
         !error && it != fs::directory_iterator(); it.increment(error)) {
      const std::string id = it->path().filename().string();
      if (it->path().extension() != ".desktop" || found.contains(id)) continue;
      found.emplace(id, parse_app(read_file(it->path()), id, it->path().string(), context));
    }
  }
  std::vector<App> out;
  for (auto &[id, app] : found)
    if (app && app->for_us && app->autostart && !app->command.empty()) out.push_back(std::move(*app));
  return out;
}

}  // namespace nde
