// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The desktop's settings, as nexo-settingsd has them. Every program that
// shows or follows one uses this, so all of them always agree.
#pragma once

#include <functional>
#include <memory>

#include "look.hpp"
#include "objects.hpp"

namespace nde {

constexpr const char *kSettingsService = "org.nexodesktop.Settings";  // and its interface
constexpr const char *kSettingsPath = "/org/nexodesktop/Settings";
constexpr const char *kDoNotDisturb = "DoNotDisturb";
constexpr const char *kSoundEffects = "SoundEffects";  // of the desktop itself
constexpr const char *kSoundClicks = "SoundClicks";    // likewise, when something is pressed
constexpr const char *kDesktopIcons = "DesktopIcons";
constexpr const char *kDesktopDrives = "DesktopDrives";        // the file system, and disks in the computer
constexpr const char *kDesktopRemovable = "DesktopRemovable";  // sticks and cards
constexpr const char *kDesktopHome = "DesktopHome";
constexpr const char *kDesktopTrash = "DesktopTrash";
constexpr const char *kWallpaper = "Wallpaper";  // a picture; empty: a pattern
constexpr const char *kWallpaperFit = "WallpaperFit";
constexpr const char *kWallpaperPattern = "WallpaperPattern";
constexpr const char *kWallpaperColour = "WallpaperColour";
constexpr const char *kWallpaperFolder = "WallpaperFolder";  // where the next one is from; empty: beside this one
constexpr const char *kWallpaperEvery = "WallpaperEvery";    // minutes until the next picture; 0: never
constexpr const char *kWallpaperShuffled = "WallpaperShuffled";
constexpr const char *kWallpaperOf = "WallpaperOf";  // of single monitors; see wallpaper_list.hpp
constexpr const char *kTheme = "Theme";      // light, dark, oled
constexpr const char *kAccent = "Accent";    // mono, blue, signal, green, violet, rose, or #rrggbb
constexpr const char *kCorners = "Corners";  // square, soft, round
constexpr const char *kStyleCorners = "StyleCorners";  // the same in other styles than ours; empty: their own
constexpr const char *kStyle = "Style";      // the id of a theme of NTK's
constexpr const char *kFont = "Font";          // a family; empty: that of the style
constexpr const char *kFixedFont = "FixedFont";  // the same for code and numbers
constexpr const char *kClearText = "ClearText";  // black on light grounds and white on dark ones, in every style
constexpr const char *kIconTheme = "IconTheme";  // empty: the one the user has elsewhere
constexpr const char *kGtkTheme = "GtkTheme";    // empty: ours; or an installed one; or:
constexpr const char *kLeaveAlone = "-";
constexpr const char *kCursorTheme = "CursorTheme";  // empty: the one the user has elsewhere
constexpr const char *kCursorSize = "CursorSize";    // pixels; 0: likewise
constexpr const char *kQtColours = "QtColours";  // ours for programs with Qt
constexpr const char *kTaskbarFloats = "TaskbarFloats";
constexpr const char *kTaskbarEdge = "TaskbarEdge";      // bottom, top, left, right
constexpr const char *kTaskbarSmall = "TaskbarSmall";
constexpr const char *kTaskbarSeconds = "TaskbarSeconds";  // on its clock
constexpr const char *kTaskbarWorkspaces = "TaskbarWorkspaces";  // a dot for each
constexpr const char *kStartMotion = "StartMotion";  // all programs come from: below, side, nowhere
constexpr const char *kStartWorkspaces = "StartWorkspaces";  // are shown there
constexpr const char *kStartFiles = "StartFiles";  // its search finds the user's files
constexpr const char *kStartStore = "StartStore";  // and programs that Flatpak has
constexpr const char *kStartLive = "StartLive";  // tiles show what is new
constexpr const char *kOverlayMusic = "OverlayMusic";  // what plays has a page in the overlay
constexpr const char *kTaskbarMusic = "TaskbarMusic";  // what plays is on it
constexpr const char *kTaskbarHiding = "TaskbarHiding";  // never, smart, always
constexpr const char *kWeatherPlace = "WeatherPlace";    // see weather.hpp; empty: no weather
constexpr const char *kWeatherFahrenheit = "WeatherFahrenheit";
constexpr const char *kColourProfiles = "ColourProfiles";  // of the monitors, as kWallpaperOf
constexpr const char *kDisplays = "Displays";  // see displays.hpp; empty: as the server has them
constexpr const char *kMouseSpeed = "MouseSpeed";  // 0 to 200, 100 changes nothing
constexpr const char *kMouseAcceleration = "MouseAcceleration";
constexpr const char *kMouseNaturalScrolling = "MouseNaturalScrolling";
constexpr const char *kMouseLeftHanded = "MouseLeftHanded";
constexpr const char *kTouchpadTapping = "TouchpadTapping";
constexpr const char *kTouchpadNaturalScrolling = "TouchpadNaturalScrolling";
constexpr const char *kKeyboardLayout = "KeyboardLayout";  // empty: as the server has it
constexpr const char *kKeyRepeatDelay = "KeyRepeatDelay";  // milliseconds
constexpr const char *kKeyRepeatRate = "KeyRepeatRate";    // a second
constexpr const char *kScreenOffAfter = "ScreenOffAfter";  // minutes; 0: never
constexpr const char *kSleepAfter = "SleepAfter";          // likewise; nexo-lock-watch does it
constexpr const char *kScreensaver = "Screensaver";  // see saver_list.hpp; empty: none
constexpr const char *kScreensaverAfter = "ScreensaverAfter";        // minutes; 0: never
constexpr const char *kScreensaverPictures = "ScreensaverPictures";  // a folder; empty: the user's own pictures
constexpr const char *kViewerGround = "ViewerGround";      // behind pictures: theme, light, dark, checks
constexpr const char *kScreenshotShow = "ScreenshotShow";  // in a window: usual (Print alone), always, never
constexpr const char *kScreenshotAdjust = "ScreenshotAdjust";  // a part can be changed before it is taken
constexpr const char *kScreenshotDelay = "ScreenshotDelay";  // seconds
constexpr const char *kLockAfter = "LockAfter";      // minutes without anybody; 0: never
// What is behind the time and the password: the wallpaper, a picture of its own, or a colour.
constexpr const char *kLockBackground = "LockBackground";  // desktop, picture, colour
constexpr const char *kLockPicture = "LockPicture";        // a file
constexpr const char *kLockBlur = "LockBlur";              // blurred behind the password
constexpr const char *kLockAtLogin = "LockAtLogin";        // also for the login screen, where all see it
constexpr const char *kLockOnSleep = "LockOnSleep";
constexpr const char *kMutedPrograms = "MutedPrograms";  // see senders.hpp
constexpr const char *kClipboardHistory = "ClipboardHistory";
constexpr const char *kClipboardForget = "ClipboardForget";  // minutes; 0: at the end of the session
constexpr const char *kNightLight = "NightLight";
constexpr const char *kNightLightTemperature = "NightLightTemperature";

class SettingsClient {
 public:
  explicit SettingsClient(std::function<void()> changed);

  bool available() const { return !values_.empty(); }
  bool has_bus() const { return bus_ != nullptr; }  // without one no answer ever comes
  bool on(const char *name) const { return get<bool>(values_, name); }
  std::string text(const char *name) const { return get<std::string>(values_, name); }
  int number(const char *name) const { return static_cast<int>(get<std::int64_t>(values_, name)); }
  Look look() const;  // as use_look() wants it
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
