// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pages about Bluetooth and sound.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Switch.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;
constexpr int kKeyWidth = 170;  // of add_key()
constexpr int kLongestName = 248;  // bytes, in Bluetooth

std::string percent_text(int percent) { return std::to_string(percent) + "%"; }

}  // namespace

void SettingsWindow::fill_bluetooth() {
  add_title(_("Bluetooth"));
  if (!bluetooth_.available()) return add_text(_("There is no Bluetooth adapter."));
  add_switch(_("Bluetooth"), bluetooth_.on(), [this](bool on) { bluetooth_.set_on(on); });
  const auto add = [this](const std::vector<nde::ListRow> &rows, const char *nothing) {
    const int height = nde::list_height(rows);
    nde::add_list(left(), y_, room(), height, rows, nothing, 0);
    y_ += height + kGap;
  };
  const std::vector<nde::BluetoothDevice> devices = bluetooth_.devices();
  std::vector<nde::ListRow> known = nde::device_rows(bluetooth_, true);  // one for each of them
  for (std::size_t i = 0; i < std::min(known.size(), devices.size()); ++i)
    known[i].more = [this, d = devices[i]] {
      device_open_ = device_open_ == d.path ? std::string() : d.path;
      device_name_typed_ = {d.name, static_cast<int>(d.name.size())};
      refresh();
    };
  add(known, _("No paired devices"));
  for (const nde::BluetoothDevice &d : devices)
    if (d.path == device_open_) add_device_options(d);
  if (!bluetooth_.on()) return;
  if (!pairing_.device().empty()) return add_pairing();

  add_heading(_("New devices"));
  std::vector<nde::ListRow> rows;
  for (const nde::BluetoothDevice &d : bluetooth_.strangers())
    rows.push_back({.name = nde::printable(d.name),
                    .state = pairing_.failed() == d.path ? _("Couldn't pair. Is it ready for that?") : _("Press to pair"),
                    .icon = d.icon.empty() ? "bluetooth-symbolic" : d.icon + "-symbolic",
                    .press = [this, d] {
                      code_typed_ = {};
                      pairing_.pair(d.path);
                    },
                    .password = {}});
  const bool searching = bluetooth_.searching();
  if (searching || !rows.empty())
    add(rows, _("Searching… The device has to be on, and visible to others."));
  add_key(searching ? _("Stop searching") : _("Search for devices"), left())->on([this, searching] {
    bluetooth_.search(!searching);
  });
  y_ += kKey + kGap;
  add_bluetooth_self();
}

void SettingsWindow::add_device_options(const nde::BluetoothDevice &d) {
  add_heading(nde::format(_("Options of %s"), nde::printable(d.name)));
  const auto rename = [this, path = d.path] { bluetooth_.rename_device(path, device_name_typed_.text); };
  add_field(device_name_typed_, room() - kKeyWidth - kGap, rename)->maximum_size(kLongestName);
  add_key(_("Rename"), left() + room() - kKeyWidth)->on(rename);
  y_ += kKey + kGap;
  add_switch(_("Connects by itself when it is near"), d.trusted, [this, path = d.path](bool on) { bluetooth_.set_trusted(path, on); });
  if (d.wakes)
    add_switch(_("Wakes the computer from sleep"), *d.wakes, [this, path = d.path](bool on) { bluetooth_.set_wakes(path, on); });
  add_switch(_("Blocked: it can't connect"), d.blocked, [this, path = d.path](bool on) { bluetooth_.set_blocked(path, on); });
  Facts facts{{_("Address"), d.address}};
  // TRANSLATORS: a number and a percent sign
  if (d.battery >= 0) facts.push_back({_("Battery"), nde::format(_("%d%%"), d.battery)});
  add_facts(facts);
  if (!d.icon.starts_with("audio")) return;
  add_key(_("Sound settings"), left())->on([this] { show_page(Page::Sound); });
  y_ += kKey + kGap;
}

void SettingsWindow::add_bluetooth_self() {
  add_heading(_("This computer"));
  if (!own_name_typed_) own_name_typed_ = Typing{bluetooth_.name(), 0};
  const auto rename = [this] { bluetooth_.rename(own_name_typed_->text); };
  add_field(*own_name_typed_, room() - kKeyWidth - kGap, rename)->maximum_size(kLongestName);
  add_key(_("Rename"), left() + room() - kKeyWidth)->on(rename);
  y_ += kKey + kGap;
  add_switch(_("Visible to other devices, for some minutes"), bluetooth_.visible(), [this](bool on) { bluetooth_.set_visible(on); });
}

void SettingsWindow::add_pairing() {
  std::string name;
  for (const nde::BluetoothDevice &d : bluetooth_.strangers())
    if (d.path == pairing_.device()) name = nde::printable(d.name);
  add_heading(nde::format(_("Pairing with %s"), name));
  int x = left();
  switch (pairing_.asks()) {
    case nde::Pairing::Asks::Nothing: add_text(_("One moment…")); break;
    case nde::Pairing::Asks::Same:
      add_text(nde::format(_("Does the device show the code %s too?"), pairing_.code()));
      add_key(_("Yes, the same"), x)->on([this] { pairing_.agree(); });
      x += kKeyWidth + kGap;
      break;
    case nde::Pairing::Asks::Type:
      add_text(nde::format(_("Type %s on the device, and then Enter."), pairing_.code()));
      break;
    case nde::Pairing::Asks::Code: {
      add_text(_("Type the code of the device. Old ones often have 0000 or 1234."));
      const auto answer = [this] { pairing_.answer(code_typed_.text); };
      add_field(code_typed_, kKeyWidth, answer)->maximum_size(16);
      x += kKeyWidth + kGap;
      add_key(_("Pair"), x)->on(answer);
      x += kKeyWidth + kGap;
      break;
    }
  }
  add_key(_("Cancel"), x)->on([this] {
    pairing_.cancel();
    refresh();
  });
  y_ += kKey + kGap;
}

void SettingsWindow::fill_sound() {
  add_title(_("Sound"));
  add_volume();
  add_microphone();
  add_programs();
  add_heading(_("Sounds of the desktop"));
  add_setting_switch(_("Sounds for notifications, devices and the volume"), nde::kSoundEffects);
  if (settings_.on(nde::kSoundEffects)) add_setting_switch(_("A click when something is pressed"), nde::kSoundClicks);
  add_sound_cards();
}

namespace {

// The names for a menu, which one is in use, and what the lines stand for.
struct DeviceMenu {
  explicit DeviceMenu(const std::vector<nde::Sound::Device> &devices) {
    for (const nde::Sound::Device &d : devices) {
      if (d.in_use) current = static_cast<int>(ids.size());
      ids.push_back(d.id);
      names.push_back(nde::printable(d.name));
    }
  }
  std::vector<std::string> ids, names;
  int current = -1;
};

}  // namespace

void SettingsWindow::add_volume() {
  const nde::Sound::State sound = sound_.state();
  if (sound.outputs.empty()) return add_text(_("There is no sound output."));
  const DeviceMenu menu(sound.outputs);
  add_menu(_("Output"), menu.names, menu.current, [this, ids = menu.ids](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < ids.size()) sound_.use_output(ids[static_cast<std::size_t>(i)]);
  });
  if (!sound.available) return;
  if (sound.ports.size() > 1) {
    std::vector<std::string> names;
    for (const nde::Sound::Choice &port : sound.ports) names.push_back(nde::printable(port.name));
    // TRANSLATORS: the socket or part that a sound card plays through, such as headphones
    add_menu(_("Plays through"), names, sound.port, [this, ports = sound.ports](int i) {
      if (i >= 0 && static_cast<std::size_t>(i) < ports.size()) sound_.use_port(ports[static_cast<std::size_t>(i)].id);
    });
  }
  add_slider(_("Volume"), {0, 100, 1}, sound.percent, percent_text,
             [this](int percent) { sound_.set_percent(percent); });
  add_switch(_("Mute"), sound.muted, [this](bool on) { sound_.set_muted(on); });
}

void SettingsWindow::add_microphone() {
  const nde::Sound::State sound = sound_.state();
  add_heading(_("Microphone"));
  if (sound.inputs.empty()) return add_text(_("There is no microphone."));
  const DeviceMenu menu(sound.inputs);
  add_menu(_("Input"), menu.names, menu.current, [this, ids = menu.ids](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < ids.size()) sound_.use_input(ids[static_cast<std::size_t>(i)]);
  });
  const nde::Sound::Microphone &mic = sound.microphone;
  if (!mic.available) return;
  add_slider(_("Loudness"), {0, 100, 1}, mic.percent, percent_text,
             [this](int percent) { sound_.set_microphone_percent(percent); });
  add_switch(_("Mute the microphone"), mic.muted, [this](bool on) { sound_.set_microphone_muted(on); });
}

void SettingsWindow::add_sound_cards() {
  const std::vector<nde::Sound::Card> cards = sound_.state().cards;
  if (cards.empty()) return;
  add_heading(_("Sound cards"));
  for (const nde::Sound::Card &card : cards) {
    std::vector<std::string> names;
    for (const nde::Sound::Choice &profile : card.profiles) names.push_back(nde::printable(profile.name));
    add_menu(nde::printable(card.name), names, card.current, [this, card](int i) {
      if (i >= 0 && static_cast<std::size_t>(i) < card.profiles.size())
        sound_.use_profile(card.id, card.profiles[static_cast<std::size_t>(i)].id);
    });
  }
}

void SettingsWindow::add_programs() {
  add_heading(_("Programs"));
  const std::vector<nde::Sound::Program> programs = sound_.state().programs;
  if (programs.empty()) return add_text(_("No program plays anything."));
  for (const nde::Sound::Program &p : programs) {
    constexpr int kIcon = 18, kMute = 40;
    const int line = y_;
    std::string text = nde::printable(p.name);
    if (!p.title.empty()) text += " · " + nde::printable(p.title);
    add_slider(nde::shortened(text, room() - kMute - kGap), {0, 100, 1}, p.percent, percent_text,
               [this, id = p.id](int percent) { sound_.set_program_percent(id, percent); });
    auto *mute = new N_Button(left() + room() - kMute, line - 2, kMute, kLine + 4);
    N_Relief::style(mute, RELIEF_STYLE_QUIET);
    if (N_Image *icon = nde::first_icon(
            {p.muted ? "audio-volume-muted-symbolic" : "audio-volume-high-symbolic"}, kIcon))
      mute->image(icon);
    mute->copy_tooltip(p.muted ? _("Let it be heard") : _("Mute"));
    mute->on([this, id = p.id, muted = p.muted] { sound_.set_program_muted(id, !muted); });
  }
}

}  // namespace nexo
