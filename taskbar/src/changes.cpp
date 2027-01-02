// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "changes.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "i18n.hpp"
#include "icons.hpp"
#include "send_cue.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kIcon = 22;
// How long after a key the sound server's answers are still about that key.
constexpr std::chrono::milliseconds kEcho{500};

const Sound::Device *output_of(const Sound::State &sound) {
  const auto it = std::ranges::find(sound.outputs, true, &Sound::Device::in_use);
  return it == sound.outputs.end() ? nullptr : &*it;
}

}  // namespace

Changes::Changes(Sources &sources, Osd &osd)
    : sources_(sources), osd_(osd), drives_([this] { look_at_drives(); }),
      usb_([this](const std::string &name, bool there) {
        constexpr const char *kUsbIcon = "drive-removable-media-usb-symbolic";
        there ? connected(kUsbIcon, name) : disconnected(kUsbIcon, name);
      }) {}

void Changes::level_was_shown() { level_shown_ = std::chrono::steady_clock::now(); }

void Changes::look(bool panel_is_open) {
  look_at_sound(panel_is_open);
  look_at_network();
  look_at_bluetooth();
}

void Changes::look_at_sound(bool panel_is_open) {
  Sound::State now = sources_.sound.state();
  if (!now.available) return sound_.reset();  // the server has ended, or starts
  const std::optional<Sound::State> before = std::exchange(sound_, now);
  if (!before) return;
  const Sound::Device *was = output_of(*before), *is = output_of(now);
  if (was && is && was->id != is->id) {  // which has a level of its own
    // TRANSLATORS: where the sound comes from now, such as "Sound: Headphones"
    osd_.show_text(first_icon({"audio-speakers-symbolic", "audio-volume-high-symbolic"}, kIcon),
                   nde::format(_("Sound: %s"), printable(is->name)));
    return;
  }
  if (before->percent == now.percent && before->muted == now.muted) return;
  if (panel_is_open || std::chrono::steady_clock::now() - level_shown_ < kEcho) return;  // there it is seen
  osd_.show_level(find_icon(sound_icon(now), kIcon), now.percent, now.muted);
  send_cue(Cue::Level);
}

void Changes::look_at_network() {
  const Network &network = sources_.network;
  if (!network.available()) return network_.reset();
  const Network::Link link = network.link();
  if (link == Network::Link::Connecting) {
    // Nothing to compare with yet: what it becomes is news.
    if (!network_) network_ = Net{Network::Link::Off, {}};
    return;
  }
  Net now{link, link == Network::Link::Wifi ? printable(network.wifi_name()) : std::string()};
  const std::optional<Net> before = std::exchange(network_, now);
  if (!before || (before->link == now.link && before->name == now.name)) return;
  const bool there = link != Network::Link::Off, wired = (there ? now : *before).link == Network::Link::Wired;
  N_Image *const icon = wired ? first_icon({there ? "network-wired-symbolic" : "network-wired-disconnected-symbolic", "network-wired-symbolic"}, kIcon)
                              : first_icon({there ? "network-wireless-symbolic" : "network-wireless-offline-symbolic", "network-wireless-symbolic"}, kIcon);
  osd_.show_text(icon, wired ? std::string(there ? _("Connected by cable") : _("The network cable is disconnected"))
                       // TRANSLATORS: %s is the name of a wireless network
                       : nde::format(there ? _("Connected to %s") : _("Disconnected from %s"), there ? now.name : before->name));
  send_cue(there ? Cue::Connected : Cue::Disconnected);
}

void Changes::look_at_bluetooth() {
  // Turned off, all of them are gone, which its user knows.
  if (!sources_.bluetooth.available() || !sources_.bluetooth.on()) return bluetooth_.reset();
  Names now;
  for (const BluetoothDevice &device : sources_.bluetooth.devices())
    if (device.connected) now.emplace(device.path, printable(device.name));
  compare(bluetooth_, std::move(now), "bluetooth-active-symbolic");
}

void Changes::look_at_drives() {
  if (!drives_.available()) return drive_names_.reset();
  Names now;
  for (const Drive &drive : drives_.all())
    if (drive.external) now.emplace(drive.uuid.empty() ? drive.id : drive.uuid, drive_name(drive));
  compare(drive_names_, std::move(now), "drive-removable-media-symbolic");
}

void Changes::compare(std::optional<Names> &before, Names now, const char *icon) {
  const std::optional<Names> was = std::exchange(before, std::move(now));
  if (!was) return;
  for (const auto &[id, name] : *was)
    if (!before->contains(id)) disconnected(icon, name);
  for (const auto &[id, name] : *before)
    if (!was->contains(id)) connected(icon, name);
}

void Changes::connected(const char *icon, const std::string &name) {
  osd_.show_text(find_icon(icon, kIcon), nde::format(_("%s is connected"), name));
  send_cue(Cue::Connected);
}

void Changes::disconnected(const char *icon, const std::string &name) {
  osd_.show_text(find_icon(icon, kIcon), nde::format(_("%s was disconnected"), name));
  send_cue(Cue::Disconnected);
}

}  // namespace nde
