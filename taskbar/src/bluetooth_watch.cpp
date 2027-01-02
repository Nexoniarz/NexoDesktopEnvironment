// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "bluetooth_watch.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <chrono>
#include <vector>

#include "i18n.hpp"
#include "notify.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr double kTryAfter = 2;    // seconds: Bluetooth may have been turned off, which is heard later
constexpr int kNearlyEmpty = 10;   // percent
constexpr long kTellAgain = 300;   // seconds: one that breaks all the time isn't news each time

long now() {
  using namespace std::chrono;
  return static_cast<long>(duration_cast<seconds>(steady_clock::now().time_since_epoch()).count());
}

const char *icon_of(const BluetoothDevice &device) { return device.icon.empty() ? "bluetooth" : device.icon.c_str(); }

}  // namespace

BluetoothWatch::~BluetoothWatch() { Ntk::remove_timeout(on_try, this); }

void BluetoothWatch::lost(const std::string &path, Bluetooth::Loss why) {
  const std::vector<BluetoothDevice> devices = bluetooth_.devices();
  const auto it = std::ranges::find(devices, path, &BluetoothDevice::path);
  if (it == devices.end()) return;
  const std::string name = printable(it->name);
  if (why == Bluetooth::Loss::Refused)
    return notify(nde::format(_("%s was disconnected"), name), _("It has to be paired again, in the settings for Bluetooth."), icon_of(*it), Urgency::Normal);
  if (why == Bluetooth::Loss::Ended) {  // turned off, mostly by its user
    const auto battery = batteries_.find(path);
    if (battery != batteries_.end() && battery->second <= kNearlyEmpty)
      notify(nde::format(_("%s was disconnected"), name), nde::format(_("Its battery is nearly empty: %d%% were left."), battery->second),
             icon_of(*it), Urgency::Normal);
    return;
  }
  if (broken_.try_emplace(path).second && !Ntk::has_timeout(on_try, this)) Ntk::add_timeout(kTryAfter, on_try, this);
}

void BluetoothWatch::on_try(void *data) {
  auto *self = static_cast<BluetoothWatch *>(data);
  if (!self->bluetooth_.on()) return self->broken_.clear();
  for (auto &[path, how] : self->broken_) {
    how.tried = true;
    self->bluetooth_.bring_back(path);
  }
  self->look();
}

void BluetoothWatch::look() {
  const std::vector<BluetoothDevice> devices = bluetooth_.devices();
  for (const BluetoothDevice &device : devices)
    if (device.battery >= 0) batteries_[device.path] = device.battery;
  if (!bluetooth_.on()) return broken_.clear();  // nobody expects them then
  std::erase_if(broken_, [&](auto &entry) {
    auto &[path, how] = entry;
    const auto it = std::ranges::find(devices, path, &BluetoothDevice::path);
    if (it == devices.end()) return true;  // forgotten
    how.weak = how.weak || it->weak;
    if (!how.tried || it->connecting) return false;
    if (it->connected || bluetooth_.failed() == path) tell(*it, it->connected, how);
    return true;  // also when the user has stopped it
  });
}

void BluetoothWatch::tell(const BluetoothDevice &device, bool back, const Broken &how) {
  if (back) {
    const auto [last, first] = told_.try_emplace(device.path, now());
    if (!first && now() - last->second < kTellAgain) return;
    last->second = now();
  }
  const auto battery = batteries_.find(device.path);
  std::string why = _("It suddenly stopped answering.");
  if (battery != batteries_.end() && battery->second <= kNearlyEmpty)
    why = nde::format(_("Its battery is nearly empty: %d%% were left."), battery->second);
  else if (how.weak) why = _("Its signal is weak. It may help to bring it nearer to the computer's antenna.");
  const std::string name = printable(device.name);
  notify(back ? nde::format(_("%s is connected again"), name) : nde::format(_("%s lost its connection"), name), why, icon_of(device), Urgency::Normal);
}

}  // namespace nde
