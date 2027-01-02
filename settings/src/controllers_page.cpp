// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Controllers for games: which there are, and what their keys do in the desktop.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "key_codes.hpp"
#include "lines.hpp"
#include "pad_words.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;
constexpr const char *kFile = "pads.conf";

std::string kind_name(nde::PadKind kind) {
  switch (kind) {
    case nde::PadKind::Xbox: return _("As on an Xbox");
    case nde::PadKind::PlayStation: return _("As on a PlayStation");
    case nde::PadKind::Nintendo: return _("As on a Nintendo");
    case nde::PadKind::Other: break;
  }
  return _("Another kind");
}

// As it can be kept in the file: pasted text may have more lines.
std::string one_line(std::string text) {
  std::ranges::replace_if(text, [](char c) { return static_cast<unsigned char>(c) < ' '; }, ' ');
  const std::size_t first = text.find_first_not_of(' ');
  return first == std::string::npos ? std::string() : text.substr(first, text.find_last_not_of(' ') - first + 1);
}

}  // namespace

void SettingsWindow::fill_controllers() {
  add_title(_("Controllers"));
  if (!pad_devices_) {
    pads_ = {};
    pads_.load(nde::config_file(kFile));
    pad_heard_text_.clear();
    ready_ = false;  // they tell while they are made
    pad_devices_ = std::make_unique<nde::PadDevices>(nde::PadDevices::Handlers{
        .changed = [this] { refresh(); }, .heard = [this](const nde::PadInfo &pad, const nde::PadEvent &event) { hear_pad(pad, event); }});
    ready_ = true;
  }
  const std::vector<nde::PadInfo> all = pad_devices_->all();
  if (all.empty()) add_text(_("No controller is connected. Plug one in, or add it on the page Bluetooth."));
  for (const nde::PadInfo &pad : all) add_controller(pad);
  if (!all.empty()) {
    pad_heard_ = new N_Box(left(), y_, room(), kLine);
    pad_heard_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    pad_heard_->copy_label(pad_heard_text_.empty() ? _("Press a key on it to see that it works.") : pad_heard_text_.c_str());
    y_ += kLine + kGap;
  }

  add_heading(_("The key Home"));
  add_switch(_("Twice: a mouse; held down: the overlay with the settings"), pads_.home, [this](bool on) {
    pads_.home = on;
    save_pads();
  });
  if (settings_.available()) add_setting_switch(_("What plays is in the overlay, to wind in"), nde::kOverlayMusic);
  N_Button *mouse = add_key(_("Mouse on or off"), left());
  mouse->on([] { if (!nde::tell_pads(nde::PadWord::Mouse)) n_alert("%s", _("The program for controllers, nexo-pads, doesn't run.")); });
  N_Button *keyboard = add_key(_("On-screen keyboard"), left() + mouse->w() + kGap);
  keyboard->on([] { if (!nde::tell_pads(nde::PadWord::Keyboard)) n_alert("%s", _("The program for controllers, nexo-pads, doesn't run.")); });
  y_ += kKey + 2 * kGap;
  add_profile();
}

// What it is, its battery, and what it has of its own.
void SettingsWindow::add_controller(const nde::PadInfo &pad) {
  constexpr int kIcon = 32, kIndent = 44, kText = 130;
  auto *icon = new N_Box(left(), y_, kIcon, 2 * kLine);
  icon->image(nde::first_icon({"input-gaming-symbolic", "input-gaming", "applications-games-symbolic"}, kIcon));
  auto *name = new N_Box(left() + kIndent, y_, room() - kIndent - kText, kLine);
  name->copy_label(nde::printable(pad.name).c_str());
  name->labelfont(NTK_HELVETICA_BOLD);
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  auto *kind = new N_Box(left() + kIndent, y_ + kLine, room() - kIndent - kText, kLine);
  kind->copy_label(kind_name(pad.kind).c_str());
  kind->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  kind->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);

  // By its number, which drivers put into the name of the battery; else there must be no doubt.
  std::vector<nde::Battery> batteries = batteries_.all();
  std::erase_if(batteries, [](const nde::Battery &b) { return b.kind != nde::Battery::Kind::Gamepad; });
  auto mine = std::ranges::find_if(batteries, [&pad](const nde::Battery &b) {
    std::string id = pad.id;
    if (b.id.find(id) != std::string::npos) return true;
    std::ranges::replace(id, ':', '_');
    return b.id.find(id) != std::string::npos;
  });
  if (mine == batteries.end() && batteries.size() == 1 && pad_devices_->all().size() == 1) mine = batteries.begin();
  if (mine != batteries.end()) {
    auto *battery = new N_Box(left() + room() - kText, y_, kText, kLine);
    battery->copy_label(nde::battery_text(*mine).c_str());
    battery->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
    if (mine->low) battery->labelcolor(N_Relief::color(RELIEF_DANGER));
  }
  y_ += 2 * kLine + kGap;

  std::vector<std::string> names;
  int current = 0;
  for (const nde::PadProfile &profile : pads_.profiles) {
    if (&profile == &pads_.profile_of(pad.id)) current = static_cast<int>(names.size());
    names.push_back(nde::profile_label(profile));
  }
  add_menu(_("Profile"), names, current, [this, id = pad.id](int i) {
    if (i < 0 || static_cast<std::size_t>(i) >= pads_.profiles.size()) return;
    profile_shown_ = pads_.pads[id].profile = pads_.profiles[static_cast<std::size_t>(i)].name;
    save_pads();
    refresh();
  });
  const auto choice = pads_.pads.find(pad.id);
  add_switch(_("A mouse as soon as it is connected"), choice != pads_.pads.end() && choice->second.mouse_at_once, [this, id = pad.id](bool on) {
    pads_.pads[id].mouse_at_once = on;
    save_pads();
  });
}

nde::PadKind SettingsWindow::kind_shown() const {
  const std::vector<nde::PadInfo> all = pad_devices_ ? pad_devices_->all() : std::vector<nde::PadInfo>{};
  for (const nde::PadInfo &pad : all)
    if (pads_.profile_of(pad.id).name == profile_shown_) return pad.kind;
  return all.empty() ? nde::PadKind::Xbox : all.front().kind;
}

void SettingsWindow::add_profile() {
  add_heading(_("Profiles: what the keys do while it is a mouse"));
  if (!pads_.find(profile_shown_)) profile_shown_ = pads_.profiles.front().name;
  std::vector<std::string> names;
  int current = 0;
  for (const nde::PadProfile &profile : pads_.profiles) {
    if (profile.name == profile_shown_) current = static_cast<int>(names.size());
    names.push_back(nde::profile_label(profile));
  }
  add_menu(_("Profile to change"), names, current, [this](int i) {
    if (i < 0 || static_cast<std::size_t>(i) >= pads_.profiles.size()) return;
    profile_shown_ = pads_.profiles[static_cast<std::size_t>(i)].name;
    refresh();
  });
  nde::PadProfile &profile = *pads_.find(profile_shown_);

  const auto percent = [](int value) { return std::to_string(value) + "%"; };
  const auto change = [this, name = profile.name](int nde::PadProfile::*part) {
    return [this, name, part](int value) {
      if (nde::PadProfile *p = pads_.find(name)) p->*part = value;
      save_pads();
    };
  };
  add_slider(_("Speed of the pointer"), {25, 300, 5}, profile.speed, percent, change(&nde::PadProfile::speed));
  add_slider(_("Speed of scrolling"), {25, 300, 5}, profile.scrolling, percent, change(&nde::PadProfile::scrolling));
  add_slider(_("Sticks count from"), {0, 50, 1}, profile.dead, percent, change(&nde::PadProfile::dead));
  add_switch(_("The right stick moves the pointer"), profile.swapped, [this, name = profile.name](bool on) {
    if (nde::PadProfile *p = pads_.find(name)) p->swapped = on;
    save_pads();
  });
  for (const auto &[key, id] : nde::kPadKeys)
    if (key != nde::PadKey::Home) add_profile_key(profile, key);

  add_heading(_("Name for a copy of this profile"));
  constexpr int kKeyWidth = 170;  // that of add_key()
  const auto copy = [this] {
    std::string name = one_line(profile_typed_.text);
    const nde::PadProfile *from = pads_.find(profile_shown_);
    if (!from) return;
    nde::PadProfile made = *from;
    if (name.empty()) name = nde::profile_label(made);
    made.name = pads_.find(name) || name == nde::profile_label(made) ? pads_.free_name(name) : name;
    profile_shown_ = made.name;
    profile_typed_ = {};
    pads_.profiles.push_back(std::move(made));
    save_pads();
    refresh();
  };
  add_field(profile_typed_, room() - 2 * (kKeyWidth + kGap), copy)->maximum_size(40);
  add_key(_("Copy"), left() + room() - 2 * kKeyWidth - kGap)->on(copy);
  N_Button *remove = add_key(_("Remove this one"), left() + room() - kKeyWidth);
  remove->on([this] {
    pads_.remove(profile_shown_);
    save_pads();
    refresh();
  });
  if (pads_.profiles.size() < 2) remove->deactivate();
  y_ += kKey + kGap;
}

void SettingsWindow::add_profile_key(nde::PadProfile &profile, nde::PadKey key) {
  std::vector<std::string> names, actions;
  for (const nde::PadAction &action : nde::pad_actions()) {
    actions.emplace_back(action.id);
    names.push_back(nde::pad_action_label(actions.back()));
  }
  const std::string now = profile.action(key);
  auto current = std::ranges::find(actions, now) - actions.begin();
  if (static_cast<std::size_t>(current) == actions.size()) {  // one of their own
    actions.push_back(now);
    names.push_back(nde::pad_action_label(now));
  }
  actions.emplace_back(nde::kPadKeysAction);
  names.emplace_back(_("Keys of the keyboard…"));
  actions.emplace_back(nde::kPadRunAction);
  names.emplace_back(_("A program…"));
  add_menu(nde::pad_key_label(key, kind_shown()), names, static_cast<int>(current), [this, actions, key, name = profile.name](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < actions.size()) choose_action(name, key, actions[static_cast<std::size_t>(i)]);
  });
}

void SettingsWindow::choose_action(const std::string &profile, nde::PadKey key, std::string action) {
  if (action == nde::kPadKeysAction) {
    const char *typed = n_input("%s", "Ctrl+c", _("Which keys? Such as Ctrl+c, Alt+F4 or space."));
    const std::string keys = typed ? one_line(typed) : "";
    if (keys.empty()) return refresh();  // the menu shows what it was
    if (nde::codes_of(keys).empty()) {
      n_alert("%s", nde::format(_("The keyboard doesn't have these keys: %s"), nde::printable(keys)).c_str());
      return refresh();
    }
    action += keys;
  } else if (action == nde::kPadRunAction) {
    const char *typed = n_input("%s", "nexo-files", _("Which program? Its command:"));
    const std::string command = typed ? one_line(typed) : "";
    if (command.empty()) return refresh();
    action += command;
  }
  if (nde::PadProfile *p = pads_.find(profile)) p->actions[key] = action;
  save_pads();
  refresh();
}

void SettingsWindow::save_pads() {
  if (!pads_.save(nde::config_file(kFile))) return n_alert("%s", _("The settings can't be saved."));
  nde::tell_pads(nde::PadWord::Reload);
}

void SettingsWindow::hear_pad(const nde::PadInfo &pad, const nde::PadEvent &event) {
  const auto *press = std::get_if<nde::PadPress>(&event);
  if (!press || !press->down) return;
  // TRANSLATORS: %s is a key of a controller, such as "A" or "Left trigger"
  pad_heard_text_ = nde::format(_("Pressed: %s"), nde::pad_key_label(press->key, pad.kind));
  if (!pad_heard_) return;
  pad_heard_->copy_label(pad_heard_text_.c_str());
  page_group_->redraw();
}

}  // namespace nexo
