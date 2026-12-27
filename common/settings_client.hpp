// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The desktop's settings, as nexo-settingsd has them. Every program that
// shows or follows one uses this, so all of them always agree.
#pragma once

#include <functional>
#include <memory>

#include "objects.hpp"

namespace nde {

constexpr const char *kSettingsService = "org.nexodesktop.Settings";  // and its interface
constexpr const char *kSettingsPath = "/org/nexodesktop/Settings";
constexpr const char *kDoNotDisturb = "DoNotDisturb";
constexpr const char *kDesktopIcons = "DesktopIcons";
constexpr const char *kWallpaper = "Wallpaper";  // a picture; empty: a pattern
constexpr const char *kWallpaperFit = "WallpaperFit";
constexpr const char *kWallpaperPattern = "WallpaperPattern";
constexpr const char *kWallpaperColour = "WallpaperColour";
constexpr const char *kTheme = "Theme";      // light, dark, oled
constexpr const char *kAccent = "Accent";    // mono, blue, signal, green, violet, rose
constexpr const char *kCorners = "Corners";  // square, soft, round
constexpr const char *kTaskbarFloats = "TaskbarFloats";
constexpr const char *kNightLight = "NightLight";
constexpr const char *kNightLightTemperature = "NightLightTemperature";

class SettingsClient {
 public:
  explicit SettingsClient(std::function<void()> changed);

  bool available() const { return !values_.empty(); }
  bool on(const char *name) const { return get<bool>(values_, name); }
  std::string text(const char *name) const { return get<std::string>(values_, name); }
  int number(const char *name) const { return static_cast<int>(get<std::int64_t>(values_, name)); }
  void set(const char *name, const Value &value);  // a bool, a string, or a number from 0 on

 private:
  bool handle(DBusMessage *message);
  void load();
  void report();

  std::function<void()> changed_;
  Properties values_;
  std::string owner_;
  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
