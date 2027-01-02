// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "store.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>

#include "colours.hpp"
#include "lines.hpp"
#include "look.hpp"
#include "saver_list.hpp"

namespace nde {

namespace {

// In kelvin: from candle light to daylight, which changes nothing.
constexpr std::uint32_t kWarmest = 2000, kDaylight = 6500, kEvening = 4000;

constexpr std::uint32_t kLockAfter = 10, kLongestLockAfter = 240;  // minutes
constexpr std::uint32_t kLongestDelay = 60;  // seconds, as nexo-screenshot takes it
constexpr std::uint32_t kClipboardForget = 60;  // minutes
constexpr std::uint32_t kLongestPlace = 400;  // bytes of a name, with its region
constexpr std::uint32_t kLongestTheme = 255;  // it is the name of a folder
constexpr std::uint32_t kScreenOffAfter = 10;  // minutes, as the X server has it
constexpr std::uint32_t kLargestCursor = 256;  // pixels
constexpr std::uint32_t kLongestWait = 7 * 24 * 60;  // minutes
constexpr std::uint32_t kNoChange = 100;  // the speed that the mouse has by itself
constexpr std::uint32_t kRepeatDelay = 400;  // milliseconds
constexpr std::uint32_t kRepeatRate = 30;    // a second
const std::string kNameLetters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.";

std::vector<std::string> pattern_names() {
  std::vector<std::string> out;
  for (const auto &[pattern, name] : kPatterns) out.emplace_back(name);
  return out;
}

std::vector<std::string> hue_names() {
  std::vector<std::string> out;
  for (const HueInfo &hue : kHues) out.emplace_back(hue.name);
  return out;
}

// D-Bus ends the connection of a program that sends other text, and a line
// break would end the line in the file.
bool is_clean_utf8(std::string_view text) {
  for (std::size_t i = 0; i < text.size();) {
    const auto first = static_cast<unsigned char>(text[i]);
    if (first < 0x20 || first == 0x7F) return false;
    const std::size_t length = first < 0x80 ? 1 : first >= 0xC2 && first < 0xE0 ? 2
                               : first >= 0xE0 && first < 0xF0 ? 3
                               : first >= 0xF0 && first < 0xF5 ? 4 : 0;
    if (length == 0 || i + length > text.size()) return false;
    std::uint32_t letter = length == 1 ? first : first & (0x7FU >> length);
    for (std::size_t k = 1; k < length; ++k) {
      const auto next = static_cast<unsigned char>(text[i + k]);
      if ((next & 0xC0) != 0x80) return false;
      letter = letter << 6 | (next & 0x3FU);
    }
    // Written longer than needed, half of a UTF-16 pair, or beyond Unicode.
    if ((length == 3 && letter < 0x800) || (length == 4 && letter < 0x10000) ||
        (letter >= 0xD800 && letter < 0xE000) || letter > 0x10FFFF)
      return false;
    i += length;
  }
  return true;
}

}  // namespace

Store::Store(std::filesystem::path file)
    : file_(std::move(file)),
      settings_{{"DoNotDisturb", "do-not-disturb", false},
                {"MutedPrograms", "muted-programs", std::string(), 0, 0, {}, kNameLetters + ";/%~"},
                {"SoundEffects", "sound-effects", true},
                {"SoundClicks", "sound-clicks", true},
                {"DesktopIcons", "desktop-icons", true},
                {"DesktopDrives", "desktop-drives", true},
                {"DesktopRemovable", "desktop-removable", true},
                {"DesktopHome", "desktop-home", false},
                {"DesktopTrash", "desktop-trash", false},
                {"Theme", "theme", std::string("light"), 0, 0, {"light", "dark", "oled"}},
                {"Accent", "accent", std::string("blue"), 0, 0,
                 {"mono", "blue", "signal", "green", "violet", "rose"}, {}, true},
                {"Corners", "corners", std::string("round"), 0, 0, {"square", "soft", "round"}},
                {"StyleCorners", "style-corners", std::string(), 0, 0, {"", "square", "soft", "round"}},
                {"Style", "style", std::string(kOwnStyle), 0, 0, {}, kNameLetters},
                {"Font", "font", std::string(), 0, kLongestTheme},
                {"FixedFont", "fixed-font", std::string(), 0, kLongestTheme},
                {"ClearText", "clear-text", false},
                {"IconTheme", "icon-theme", std::string(), 0, kLongestTheme},
                {"GtkTheme", "gtk-theme", std::string(), 0, kLongestTheme},
                {"CursorTheme", "cursor-theme", std::string(), 0, kLongestTheme},
                {"CursorSize", "cursor-size", std::uint32_t{0}, 0, kLargestCursor},
                {"QtColours", "qt-colours", true},
                {"TaskbarFloats", "taskbar-floats", true},
                {"TaskbarEdge", "taskbar-edge", std::string("bottom"), 0, 0, {"bottom", "top", "left", "right"}},
                {"TaskbarSmall", "taskbar-small", false},
                {"TaskbarSeconds", "taskbar-seconds", false},
                {"TaskbarWorkspaces", "taskbar-workspaces", true},
                {"StartMotion", "start-motion", std::string("below"), 0, 0, {"below", "side", "nowhere"}},
                {"StartWorkspaces", "start-workspaces", true},
                {"StartFiles", "start-files", true},
                {"StartStore", "start-store", true},
                {"StartLive", "start-live", true},
                {"TaskbarMusic", "taskbar-music", true},
                {"OverlayMusic", "overlay-music", true},
                {"TaskbarHiding", "taskbar-hiding", std::string("never"), 0, 0, {"never", "smart", "always"}},
                {"WeatherPlace", "weather-place", std::string(), 0, kLongestPlace},
                {"WeatherFahrenheit", "weather-fahrenheit", false},
                {"Displays", "displays", std::string(), 0, 0, {}, kNameLetters + "=@+;"},
                {"ColourProfiles", "colour-profiles", std::string(), 0, 0, {}, kNameLetters + "=;/%~"},
                {"MouseSpeed", "mouse-speed", kNoChange, 0, 2 * kNoChange},
                {"MouseAcceleration", "mouse-acceleration", true},
                {"MouseNaturalScrolling", "mouse-natural-scrolling", false},
                {"MouseLeftHanded", "mouse-left-handed", false},
                {"TouchpadTapping", "touchpad-tapping", true},
                {"TouchpadNaturalScrolling", "touchpad-natural-scrolling", true},
                {"KeyboardLayout", "keyboard-layout", std::string(), 0, 0, {}, kNameLetters},
                {"KeyRepeatDelay", "key-repeat-delay", kRepeatDelay, 150, 1500},
                {"KeyRepeatRate", "key-repeat-rate", kRepeatRate, 5, 80},
                {"Wallpaper", "wallpaper", std::string()},
                {"WallpaperFit", "wallpaper-fit", std::string("fill"), 0, 0,
                 {"fill", "fit", "center", "stretch", "tile"}},
                {"WallpaperFolder", "wallpaper-folder", std::string()},
                {"WallpaperEvery", "wallpaper-every", std::uint32_t{0}, 0, kLongestWait},
                {"WallpaperShuffled", "wallpaper-shuffled", true},
                {"WallpaperOf", "wallpaper-of", std::string(), 0, 0, {}, kNameLetters + "=;/%~"},
                {"WallpaperPattern", "wallpaper-pattern", std::string("waves"), 0, 0, pattern_names()},
                {"WallpaperColour", "wallpaper-colour", std::string("blue"), 0, 0, hue_names()},
                {"Screensaver", "screensaver", std::string(kFirstScene), 0, kLongestTheme},
                {"ScreensaverAfter", "screensaver-after", kSaverAfter, 0, kLongestLockAfter},
                {"ScreensaverPictures", "screensaver-pictures", std::string()},
                {"ViewerGround", "viewer-ground", std::string("theme"), 0, 0, {"theme", "light", "dark", "checks"}},
                {"ScreenshotShow", "screenshot-show", std::string("usual"), 0, 0, {"usual", "always", "never"}},
                {"ScreenshotDelay", "screenshot-delay", std::uint32_t{0}, 0, kLongestDelay},
                {"ScreenshotAdjust", "screenshot-adjust", true},
                {"LockAfter", "lock-after", kLockAfter, 0, kLongestLockAfter},
                {"LockOnSleep", "lock-on-sleep", true},
                {"LockBackground", "lock-background", std::string("desktop"), 0, 0, {"desktop", "picture", "colour"}},
                {"LockPicture", "lock-picture", std::string()},
                {"LockBlur", "lock-blur", true},
                {"LockAtLogin", "lock-at-login", true},
                {"ScreenOffAfter", "screen-off-after", kScreenOffAfter, 0, kLongestLockAfter},
                {"SleepAfter", "sleep-after", std::uint32_t{0}, 0, kLongestLockAfter},
                {"ClipboardHistory", "clipboard-history", true},
                {"ClipboardForget", "clipboard-forget", kClipboardForget, 0, kLongestLockAfter},
                {"NightLight", "night-light", false},
                {"NightLightTemperature", "night-light-temperature", kEvening, kWarmest,
                 kDaylight}} {}

void Store::load() {
  read_lines(file_, [this](std::string_view key, const std::string &text) {
    const auto it = std::ranges::find(settings_, key, &Setting::key);
    if (it == settings_.end()) return;
    if (std::holds_alternative<bool>(it->value)) {
      if (text == "yes" || text == "no") it->value = text == "yes";
      return;
    }
    if (std::holds_alternative<std::string>(it->value)) {
      // What the style was called until 27.01.
      const std::string now = it->key == std::string_view("style") && text == "windows-classic" ? "retro" : text;
      if (allowed(*it, now)) it->value = now;
      return;
    }
    std::uint32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error == std::errc() && end == text.data() + text.size() && allowed(*it, number))
      it->value = number;
  });
}

const Store::Setting *Store::find(const std::string &name) const {
  const auto it = std::ranges::find(settings_, name, &Setting::name);
  return it == settings_.end() ? nullptr : &*it;
}

bool Store::on(const std::string &name) const {
  const Setting *setting = find(name);
  const bool *value = setting ? std::get_if<bool>(&setting->value) : nullptr;
  return value && *value;
}

std::uint32_t Store::number(const std::string &name) const {
  const Setting *setting = find(name);
  const std::uint32_t *value = setting ? std::get_if<std::uint32_t>(&setting->value) : nullptr;
  return value ? *value : 0;
}

bool Store::is_default(const std::string &name) const {
  const Setting *setting = find(name);
  const auto was = std::ranges::find(defaults_, name, &Setting::name);
  return setting && was != defaults_.end() && setting->value == was->value;
}

std::string Store::text(const std::string &name) const {
  const Setting *setting = find(name);
  const std::string *value = setting ? std::get_if<std::string>(&setting->value) : nullptr;
  return value ? *value : std::string();
}

bool Store::allowed(const Setting &setting, const Value &value) {
  if (setting.value.index() != value.index()) return false;
  if (const auto *number = std::get_if<std::uint32_t>(&value))
    return *number >= setting.least && *number <= setting.most;
  if (const auto *text = std::get_if<std::string>(&value)) {
    if (setting.colours && read_rgb(*text)) return true;
    if (!setting.choices.empty()) return std::ranges::find(setting.choices, *text) != setting.choices.end();
    constexpr std::size_t kLongest = 4096;  // PATH_MAX nearly everywhere
    if (!setting.letters.empty())
      return text->size() < kLongest && text->find_first_not_of(setting.letters) == std::string::npos;
    if (setting.most > 0) return text->size() <= setting.most && is_clean_utf8(*text);
    return text->empty() || (text->front() == '/' && text->size() < kLongest && is_clean_utf8(*text));
  }
  return true;
}

Store::Result Store::set(const std::string &name, const Value &value) {
  const auto it = std::ranges::find(settings_, name, &Setting::name);
  if (it == settings_.end()) return Result::Unknown;
  if (!allowed(*it, value)) return Result::Wrong;
  if (it->value == value) return Result::Same;
  it->value = value;
  std::string text = "# The settings of the Nexo Desktop Environment, written by nexo-settingsd.\n";
  for (const Setting &s : settings_) {
    text += s.key + "=";
    if (const bool *on = std::get_if<bool>(&s.value)) text += *on ? "yes" : "no";
    else if (const auto *number = std::get_if<std::uint32_t>(&s.value)) text += std::to_string(*number);
    else text += std::get<std::string>(s.value);
    text += "\n";
  }
  return write_file(file_, text) ? Result::Changed : Result::NotSaved;
}

}  // namespace nde
