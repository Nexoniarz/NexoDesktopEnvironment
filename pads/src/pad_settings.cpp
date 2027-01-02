// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "pad_settings.hpp"

#include <algorithm>
#include <charconv>

#include "i18n.hpp"
#include "lines.hpp"
#include "text.hpp"

// The texts of a table: marked here, translated where they are shown.
#define N_(text) text

namespace nde {

namespace {

constexpr std::size_t kMostProfiles = 50, kMostPads = 200, kLongestName = 60;
constexpr const char *kStandard = "Standard", *kMedia = "Media";

int number(const std::string &text, int least, int most, int otherwise) {
  int out = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
  return error == std::errc{} && end == text.data() + text.size() ? std::clamp(out, least, most) : otherwise;
}

}  // namespace

const std::vector<PadAction> &pad_actions() {
  static const std::vector<PadAction> kActions{
      {"nothing", N_("Nothing"), ""},
      {"click", N_("Click"), ""},
      {"right-click", N_("Right click"), ""},
      {"middle-click", N_("Middle click"), ""},
      {"page-back", N_("Back, as in a browser"), ""},
      {"page-forward", N_("Forward, as in a browser"), ""},
      {"slow", N_("Slow pointer while it is held"), ""},
      {"enter", N_("Enter"), "Return"},
      {"escape", N_("Escape"), "Escape"},
      {"tab", N_("Tab"), "Tab"},
      {"space", N_("Space"), "space"},
      {"backspace", N_("Backspace"), "BackSpace"},
      {"arrow-up", N_("Arrow up"), "Up"},
      {"arrow-down", N_("Arrow down"), "Down"},
      {"arrow-left", N_("Arrow left"), "Left"},
      {"arrow-right", N_("Arrow right"), "Right"},
      {"page-up", N_("Page up"), "Prior"},
      {"page-down", N_("Page down"), "Next"},
      {"copy", N_("Copy"), "Ctrl+c"},
      {"paste", N_("Paste"), "Ctrl+v"},
      {"start", N_("Start"), "Super"},
      {"quick-settings", N_("Quick settings"), "Super+a"},
      {"next-window", N_("Next window"), "Alt+Tab"},
      {"close-window", N_("Close the window"), "Alt+F4"},
      {"show-desktop", N_("Show the desktop"), "Super+d"},
      {"keyboard", N_("On-screen keyboard"), ""},
      {"overlay", N_("Overlay with the settings"), ""},
      {"mouse", N_("Mouse on or off"), ""},
      {"play", N_("Play or pause"), "XF86AudioPlay"},
      {"next-song", N_("Next song"), "XF86AudioNext"},
      {"previous-song", N_("Previous song"), "XF86AudioPrev"},
      {"louder", N_("Louder"), "XF86AudioRaiseVolume"},
      {"quieter", N_("Quieter"), "XF86AudioLowerVolume"},
      {"mute", N_("Mute"), "XF86AudioMute"},
      {"screenshot", N_("Picture of the screen"), "Super+Print"}};
  return kActions;
}

std::string pad_action_label(const std::string &action) {
  const auto &all = pad_actions();
  const auto it = std::ranges::find(all, action, &PadAction::id);
  if (it != all.end()) return _(it->label);
  // TRANSLATORS: what a key of a controller does; %s is such as "Ctrl+C"
  if (action.starts_with(kPadKeysAction)) return nde::format(_("Keys: %s"), printable(action.substr(kPadKeysAction.size())));
  // TRANSLATORS: what a key of a controller does; %s is a command
  if (action.starts_with(kPadRunAction)) return nde::format(_("Program: %s"), printable(action.substr(kPadRunAction.size())));
  return printable(action);
}

std::string PadProfile::action(PadKey key) const {
  const auto it = actions.find(key);
  return it == actions.end() ? "nothing" : it->second;
}

PadProfile standard_profile() {
  return {.name = kStandard,
          .actions = {{PadKey::South, "click"}, {PadKey::East, "right-click"}, {PadKey::West, "backspace"}, {PadKey::North, "keyboard"},
                      {PadKey::LeftShoulder, "page-back"}, {PadKey::RightShoulder, "page-forward"},
                      {PadKey::LeftTrigger, "slow"}, {PadKey::RightTrigger, "click"},
                      {PadKey::Select, "escape"}, {PadKey::Start, "start"},
                      {PadKey::LeftStick, "middle-click"}, {PadKey::RightStick, "next-window"},
                      {PadKey::Up, "arrow-up"}, {PadKey::Down, "arrow-down"}, {PadKey::Left, "arrow-left"}, {PadKey::Right, "arrow-right"},
                      {PadKey::Extra, "screenshot"}}};
}

PadProfile media_profile() {
  PadProfile out = standard_profile();
  out.name = kMedia;
  out.actions[PadKey::West] = "play";
  out.actions[PadKey::LeftShoulder] = "previous-song";
  out.actions[PadKey::RightShoulder] = "next-song";
  out.actions[PadKey::Up] = "louder";
  out.actions[PadKey::Down] = "quieter";
  return out;
}

std::string profile_label(const PadProfile &profile) {
  // TRANSLATORS: a profile for controllers, with the usual keys
  if (profile.name == kStandard) return _("Standard");
  // TRANSLATORS: a profile for controllers, for music and films
  if (profile.name == kMedia) return _("Music and films");
  return printable(profile.name);
}

bool PadSettings::load(const std::filesystem::path &file) {
  PadSettings read;
  read.profiles.clear();
  PadProfile *profile = nullptr;
  PadChoice *pad = nullptr;
  const bool there = read_lines(file, [&](std::string_view name, const std::string &value) {
    if (name == "home") read.home = value != "no";
    if (name == "profile") {
      pad = nullptr;
      profile = nullptr;
      if (value.empty() || value.size() > kLongestName || read.profiles.size() >= kMostProfiles || read.find(value)) return;
      profile = &read.profiles.emplace_back(PadProfile{.name = value, .actions = {}});
    } else if (name == "pad") {
      profile = nullptr;
      pad = value.empty() || read.pads.size() >= kMostPads ? nullptr : &read.pads[value];
    } else if (pad) {
      if (name == "uses") pad->profile = value;
      if (name == "mouse-at-once") pad->mouse_at_once = value == "yes";
    } else if (profile) {
      constexpr int kLeast = 10, kMost = 400, kMostDead = 60;
      if (name == "speed") profile->speed = number(value, kLeast, kMost, profile->speed);
      if (name == "scrolling") profile->scrolling = number(value, kLeast, kMost, profile->scrolling);
      if (name == "dead") profile->dead = number(value, 0, kMostDead, profile->dead);
      if (name == "swapped") profile->swapped = value == "yes";
      if (const auto key = pad_key_by_name(name); key && *key != PadKey::Home) profile->actions[*key] = value;
    }
  });
  if (read.profiles.empty()) read.profiles = PadSettings().profiles;
  *this = std::move(read);
  return there;
}

bool PadSettings::save(const std::filesystem::path &file) const {
  std::string text = "# Controllers: what their keys do while they are a mouse. Written by the settings program.\n";
  text += home ? "home=yes\n" : "home=no\n";
  for (const PadProfile &p : profiles) {
    text += "profile=" + p.name + "\nspeed=" + std::to_string(p.speed) + "\nscrolling=" + std::to_string(p.scrolling) +
            "\ndead=" + std::to_string(p.dead) + "\nswapped=" + (p.swapped ? "yes" : "no") + "\n";
    for (const auto &[key, action] : p.actions) text.append(name_of(key)).append("=").append(action).append("\n");
  }
  for (const auto &[id, choice] : pads)
    text += "pad=" + id + "\nuses=" + choice.profile + "\nmouse-at-once=" + (choice.mouse_at_once ? "yes" : "no") + "\n";
  return write_file(file, text);
}

PadProfile *PadSettings::find(const std::string &name) {
  const auto it = std::ranges::find(profiles, name, &PadProfile::name);
  return it == profiles.end() ? nullptr : &*it;
}

const PadProfile &PadSettings::profile_of(const std::string &pad) const {
  if (const auto choice = pads.find(pad); choice != pads.end())
    if (const auto it = std::ranges::find(profiles, choice->second.profile, &PadProfile::name); it != profiles.end()) return *it;
  return profiles.front();
}

std::string PadSettings::free_name(const std::string &wanted) const {
  const std::string base = wanted.substr(0, wanted.find_last_not_of("0123456789 ") + 1);
  for (int i = 2;; ++i) {
    const std::string name = base + " " + std::to_string(i);
    if (std::ranges::find(profiles, name, &PadProfile::name) == profiles.end()) return name;
  }
}

void PadSettings::remove(const std::string &name) {
  if (profiles.size() > 1) std::erase_if(profiles, [&name](const PadProfile &p) { return p.name == name; });
}

}  // namespace nde
