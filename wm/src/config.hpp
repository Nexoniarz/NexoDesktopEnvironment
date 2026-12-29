// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The settings file: an INI file with [general] and [keys]. Parsing never
// fails as a whole; each bad line gives a warning and keeps the default, so a
// typo can't lock the user out of the desktop.
#pragma once

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace nexowm {

enum class ThemeName { Oled, Dark, Light };
enum class Accent { Mono, Blue, Signal, Green, Violet, Rose };
enum class FocusMode { Click, Sloppy };

struct Config {
  ThemeName theme = ThemeName::Oled;
  Accent accent = Accent::Mono;
  FocusMode focus = FocusMode::Click;
  std::string font = "IBM Plex Sans, Inter, sans-serif";
  int workspaces = 4;
  int snap_distance = 12;    // pixels at scale 1; 0 turns snapping off
  int scale_percent = 0;     // 0: follow Xft.dpi
  bool xorg_warning = true;  // the notice shown on the X.Org Server
  // Key combination ("Super+Left") to action ("tile-left", "exec:xterm").
  std::map<std::string, std::string> keys;
  // Of a style that isn't our own, by the names in decoration.cpp: 0xAARRGGBB.
  std::map<std::string, std::uint32_t, std::less<>> colors;

  Config();
};

struct ConfigResult {
  Config config;
  std::vector<std::string> warnings;
};

ConfigResult parse_config(std::istream &in);

// Reads `path`; a missing file gives the defaults without a warning.
ConfigResult load_config(const std::string &path);

// Sets what a text like "light blue text=RRGGBB" names; other words are left alone.
void apply_theme(Config &config, std::string_view text);

// $XDG_CONFIG_HOME/nexo/nexowm.conf, or "" when there is no home directory.
std::string default_config_path();

bool is_known_action(std::string_view action);

// Splits a command into arguments: spaces separate, quotes and backslashes
// protect. No shell is involved. Empty on an unfinished quote.
std::vector<std::string> split_command(std::string_view command);

}  // namespace nexowm
