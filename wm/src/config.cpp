// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "config.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>

namespace nexowm {

namespace {

constexpr int kMaxWorkspaces = 32;
constexpr int kMaxSnapDistance = 200;
constexpr int kMinScalePercent = 50;
constexpr int kMaxScalePercent = 400;
constexpr std::string_view kExecPrefix = "exec:";

constexpr std::array<std::string_view, 29> kActions{
    "none",          "close",         "kill",           "minimize",
    "maximize",      "fullscreen",    "tile-left",      "tile-right",
    "above",         "sticky",        "show-desktop",   "switch-windows",
    "switch-windows-back",            "workspace-next", "workspace-previous",
    "terminal",      "raise",         "lower",         "reload",         "quit",
    "tile-up",       "tile-down",     "start",
    "quick-settings", "menu",         "move",           "resize",
    "move-to-workspace-next",         "move-to-workspace-previous"};

std::string_view trim(std::string_view s) {
  constexpr std::string_view kSpace = " \t\r";
  const auto first = s.find_first_not_of(kSpace);
  if (first == std::string_view::npos) return {};
  return s.substr(first, s.find_last_not_of(kSpace) - first + 1);
}

std::optional<int> parse_int(std::string_view s, int min, int max) {
  int value = 0;
  const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), value);
  if (error != std::errc{} || end != s.data() + s.size() || value < min || value > max)
    return std::nullopt;
  return value;
}

template <typename T, std::size_t N>
bool assign_choice(T &out, std::string_view value,
                   const std::array<std::pair<std::string_view, T>, N> &choices) {
  for (const auto &[name, choice] : choices) {
    if (name == value) {
      out = choice;
      return true;
    }
  }
  return false;
}

bool assign_int(int &out, std::string_view value, int min, int max) {
  const auto parsed = parse_int(value, min, max);
  if (parsed) out = *parsed;
  return parsed.has_value();
}

enum class Outcome { Ok, UnknownKey, BadValue };

Outcome set_general(Config &c, std::string_view key, std::string_view value) {
  const auto checked = [](bool ok) { return ok ? Outcome::Ok : Outcome::BadValue; };
  if (key == "theme") {
    constexpr std::array<std::pair<std::string_view, ThemeName>, 3> kThemes{
        {{"oled", ThemeName::Oled}, {"dark", ThemeName::Dark}, {"light", ThemeName::Light}}};
    return checked(assign_choice(c.theme, value, kThemes));
  }
  if (key == "accent") {
    constexpr std::array<std::pair<std::string_view, Accent>, 6> kAccents{
        {{"mono", Accent::Mono}, {"blue", Accent::Blue}, {"signal", Accent::Signal},
         {"green", Accent::Green}, {"violet", Accent::Violet}, {"rose", Accent::Rose}}};
    return checked(assign_choice(c.accent, value, kAccents));
  }
  if (key == "focus") {
    constexpr std::array<std::pair<std::string_view, FocusMode>, 2> kModes{
        {{"click", FocusMode::Click}, {"sloppy", FocusMode::Sloppy}}};
    return checked(assign_choice(c.focus, value, kModes));
  }
  if (key == "moving") {
    constexpr std::array<std::pair<std::string_view, Moving>, 2> kWays{{{"whole", Moving::Whole}, {"outline", Moving::Outline}}};
    return checked(assign_choice(c.moving, value, kWays));
  }
  if (key == "shake") {
    constexpr std::array<std::pair<std::string_view, Shaking>, 3> kWays{
        {{"off", Shaking::Off}, {"all", Shaking::All}, {"monitor", Shaking::Monitor}}};
    return checked(assign_choice(c.shaking, value, kWays));
  }
  if (key == "shake-turns") {
    constexpr int kFewest = 2, kMost = 8;  // once there and back is ordinary moving
    return checked(assign_int(c.shake_turns, value, kFewest, kMost));
  }
  if (key == "font") {
    if (value.empty()) return Outcome::BadValue;
    c.font = value;
    return Outcome::Ok;
  }
  if (key == "workspaces") return checked(assign_int(c.workspaces, value, 1, kMaxWorkspaces));
  if (key == "snap-distance")
    return checked(assign_int(c.snap_distance, value, 0, kMaxSnapDistance));
  if (key == "scale") {
    if (value == "auto") {
      c.scale_percent = 0;
      return Outcome::Ok;
    }
    return checked(assign_int(c.scale_percent, value, kMinScalePercent, kMaxScalePercent));
  }
  if (key == "default-keys") {
    bool keep = true;
    constexpr std::array<std::pair<std::string_view, bool>, 2> kBools{{{"yes", true}, {"no", false}}};
    if (!assign_choice(keep, value, kBools)) return Outcome::BadValue;
    if (!keep) c.keys.clear();  // also those that a later version adds
    return Outcome::Ok;
  }
  if (key == "xorg-warning") {
    constexpr std::array<std::pair<std::string_view, bool>, 2> kBools{
        {{"yes", true}, {"no", false}}};
    return checked(assign_choice(c.xorg_warning, value, kBools));
  }
  return Outcome::UnknownKey;
}

}  // namespace

namespace {

// "text=RRGGBB"
bool set_color(Config &config, std::string_view word) {
  constexpr std::size_t kDigits = 6;
  constexpr int kHex = 16;
  constexpr std::uint32_t kOpaque = 0xFF000000U;
  const std::size_t equals = word.find('=');
  if (equals == std::string_view::npos || word.size() - equals - 1 != kDigits) return false;
  std::uint32_t rgb = 0;
  const auto [end, error] = std::from_chars(word.data() + equals + 1, word.data() + word.size(), rgb, kHex);
  if (error != std::errc{} || end != word.data() + word.size()) return false;
  config.colors.insert_or_assign(std::string(word.substr(0, equals)), kOpaque | rgb);
  return true;
}

// The corners of our own style: "square", "soft" or "round".
bool set_corners(Config &config, std::string_view word) {
  struct Corners {
    std::string_view name;
    int window, key;
  };
  constexpr std::array<Corners, 3> kCorners{{{"square", 4, 3}, {"soft", 8, 5}, {"round", 12, 6}}};
  for (const Corners &corners : kCorners)
    if (corners.name == word) {
      config.window_radius = corners.window;
      config.key_radius = corners.key;
      return true;
    }
  return false;
}

// "window-radius=8", "font=Segoe+UI,Selawik", and how buttons are drawn: "key-drawing=flat"
bool set_shape(Config &config, std::string_view word) {
  constexpr int kLargest = 24;  // a title bar isn't much higher
  constexpr std::array<std::pair<std::string_view, KeyDrawing>, 3> kDrawings{
      {{"relief", KeyDrawing::Relief}, {"flat", KeyDrawing::Flat}, {"bevel", KeyDrawing::Bevel}}};
  const std::size_t equals = word.find('=');
  if (equals == std::string_view::npos) return false;
  const std::string_view name = word.substr(0, equals), value = word.substr(equals + 1);
  if (name == "font" && !value.empty()) {
    config.font = value;
    std::ranges::replace(config.font, '+', ' ');  // a space ends a word
    return true;
  }
  if (name == "window-radius") return assign_int(config.window_radius, value, 0, kLargest);
  if (name == "key-radius") return assign_int(config.key_radius, value, 0, kLargest);
  return name == "key-drawing" && assign_choice(config.key_drawing, value, kDrawings);
}

}  // namespace

void apply_theme(Config &config, std::string_view text) {
  while (!text.empty()) {
    const std::size_t end = std::min(text.find(' '), text.size());
    const std::string_view word = text.substr(0, end);
    if (!set_shape(config, word) && !set_corners(config, word) && !set_color(config, word) && set_general(config, "theme", word) != Outcome::Ok) set_general(config, "accent", word);
    text.remove_prefix(std::min(end + 1, text.size()));
  }
}

namespace {

Outcome set_key(Config &c, std::string_view key, std::string_view value) {
  if (!is_known_action(value)) return Outcome::BadValue;
  c.keys[std::string(key)] = value;
  return Outcome::Ok;
}

}  // namespace

Config::Config()
    : keys{{"Alt+Tab", "switch-windows"},
           {"Alt+Shift+Tab", "switch-windows-back"},
           {"Alt+F4", "close"},
           {"Alt+space", "menu"},
           {"Alt+F7", "move"},
           {"Alt+F8", "resize"},
           {"Super+Up", "maximize"},
           {"Super+Down", "minimize"},
           {"Super+Left", "tile-left"},
           {"Super+Right", "tile-right"},
           {"Super+Shift+Up", "tile-up"},
           {"Super+Shift+Down", "tile-down"},
           {"Super+F", "fullscreen"},
           {"Super", "start"},
           {"Super+A", "quick-settings"},
           {"Super+D", "show-desktop"},
           {"Super+L", "exec:nexo-lock"},
           {"Ctrl+Shift+Escape", "exec:nexo-monitor"},
           {"Super+V", "exec:nexo-clipboard --history"},
           {"Super+Return", "terminal"},
           {"Print", "exec:nexo-screenshot"},
           {"Super+Print", "exec:nexo-screenshot --screen"},
           {"Alt+Print", "exec:nexo-screenshot --window"},
           {"Shift+Print", "exec:nexo-screenshot --area"},
           {"Super+Shift+S", "exec:nexo-screenshot --area"},
           {"Ctrl+Alt+Left", "workspace-previous"},
           {"Ctrl+Alt+Right", "workspace-next"},
           {"Super+1", "workspace-1"},
           {"Super+2", "workspace-2"},
           {"Super+3", "workspace-3"},
           {"Super+4", "workspace-4"},
           {"Super+Shift+1", "move-to-workspace-1"},
           {"Super+Shift+2", "move-to-workspace-2"},
           {"Super+Shift+3", "move-to-workspace-3"},
           {"Super+Shift+4", "move-to-workspace-4"}} {}

bool is_known_action(std::string_view action) {
  if (action.starts_with(kExecPrefix))
    return !split_command(action.substr(kExecPrefix.size())).empty();
  for (const std::string_view prefix : {"workspace-", "move-to-workspace-"}) {
    if (action.starts_with(prefix) &&
        parse_int(action.substr(prefix.size()), 1, kMaxWorkspaces))
      return true;
  }
  return std::ranges::find(kActions, action) != kActions.end();
}

ConfigResult parse_config(std::istream &in) {
  ConfigResult result;
  std::string line, section;  // empty: before the first one
  for (int number = 1; std::getline(in, line); ++number) {
    const auto warn = [&](std::string_view what) {
      result.warnings.push_back("line " + std::to_string(number) + ": " + std::string(what));
    };
    const std::string_view text = trim(line);
    if (text.empty() || text.front() == '#' || text.front() == ';') continue;
    if (text.front() == '[') {
      section = text.back() == ']' ? trim(text.substr(1, text.size() - 2)) : text;
      if (section != "general" && section != "keys") warn("unknown section");
      continue;
    }
    const auto equals = text.find('=');
    if (equals == std::string_view::npos) {
      warn("expected \"name = value\"");
      continue;
    }
    const std::string_view key = trim(text.substr(0, equals));
    const std::string_view value = trim(text.substr(equals + 1));
    if (section.empty()) warn("setting \"" + std::string(key) + "\" before any [section]");
    if (section != "general" && section != "keys") continue;  // others: warned at the header
    switch (section == "keys" ? set_key(result.config, key, value)
                              : set_general(result.config, key, value)) {
      case Outcome::Ok: break;
      case Outcome::UnknownKey: warn("unknown setting \"" + std::string(key) + "\""); break;
      case Outcome::BadValue:
        warn("bad value \"" + std::string(value) + "\" for \"" + std::string(key) + "\"");
        break;
    }
  }
  return result;
}

ConfigResult load_config(const std::string &path) {
  if (path.empty()) return {};
  errno = 0;
  std::ifstream file(path);
  if (!file) {
    const int error = errno;
    ConfigResult result;
    if (error != ENOENT)
      result.warnings.push_back("cannot read " + path + ": " + std::strerror(error));
    return result;
  }
  return parse_config(file);
}

std::string default_config_path() {
  std::filesystem::path base;
  // The XDG specification says to ignore relative paths here.
  if (const char *xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] == '/') {
    base = xdg;
  } else if (const char *home = std::getenv("HOME"); home && home[0] != '\0') {
    base = std::filesystem::path(home) / ".config";
  } else {
    return {};
  }
  return (base / "nexo" / "nexowm.conf").string();
}

std::vector<std::string> split_command(std::string_view s) {
  std::vector<std::string> args;
  std::string current;
  bool in_word = false;
  char quote = '\0';
  for (std::size_t i = 0; i < s.size(); ++i) {
    const char ch = s[i];
    if (ch == '\\' && quote != '\'' && i + 1 < s.size()) {
      current += s[++i];
      in_word = true;
    } else if (quote != '\0') {
      if (ch == quote) quote = '\0';
      else current += ch;
    } else if (ch == '"' || ch == '\'') {
      quote = ch;
      in_word = true;
    } else if (ch == ' ' || ch == '\t') {
      if (in_word) args.push_back(std::move(current));
      current.clear();
      in_word = false;
    } else {
      current += ch;
      in_word = true;
    }
  }
  if (quote != '\0') return {};
  if (in_word) args.push_back(std::move(current));
  return args;
}

}  // namespace nexowm
