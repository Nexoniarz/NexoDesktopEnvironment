// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "bluetooth.hpp"

#include <algorithm>
#include <utility>

namespace nde {

namespace {
constexpr const char *kService = "org.bluez";
constexpr const char *kAdapter = "org.bluez.Adapter1";
constexpr const char *kDevice = "org.bluez.Device1";
constexpr const char *kBattery = "org.bluez.Battery1";
}  // namespace

Bluetooth::Bluetooth(std::function<void()> changed)
    : changed_(std::move(changed)), tree_(kService, "/", {.changed = [this] { look(); }, .now = {}}) {}

void Bluetooth::look() {
  Seen now{available(), on(), searching(), devices(), strangers()};
  if (seen_ == now) return;
  seen_ = std::move(now);
  changed_();
}

std::string Bluetooth::adapter() const {
  for (const auto &[path, interfaces] : tree_.all())
    if (interfaces.contains(kAdapter)) return path;
  return {};
}

bool Bluetooth::on() const {
  const Properties *p = tree_.find(adapter(), kAdapter);
  return p && get<bool>(*p, "Powered");
}

std::vector<BluetoothDevice> Bluetooth::all(bool paired) const {
  std::vector<BluetoothDevice> out;
  for (const auto &[path, interfaces] : tree_.all()) {
    const Properties *p = tree_.find(path, kDevice);
    if (!p || get<bool>(*p, "Paired") != paired) continue;
    BluetoothDevice device{.path = path,
                           .name = get<std::string>(*p, paired ? "Alias" : "Name"),
                           .icon = get<std::string>(*p, "Icon"),
                           .connected = get<bool>(*p, "Connected")};
    if (const Properties *battery = tree_.find(path, kBattery))
      device.battery = static_cast<int>(get<std::int64_t>(*battery, "Percentage", -1));
    out.push_back(std::move(device));
  }
  return out;
}

std::vector<BluetoothDevice> Bluetooth::strangers() const {
  std::vector<BluetoothDevice> out = all(false);
  // Without a name they are beacons and the like, dozens in a town.
  std::erase_if(out, [](const BluetoothDevice &d) { return d.name.empty(); });
  // Not by how near they are: they would move about under the pointer.
  std::ranges::stable_sort(out, {}, &BluetoothDevice::name);
  return out;
}

bool Bluetooth::searching() const {
  const Properties *p = tree_.find(adapter(), kAdapter);
  return p && get<bool>(*p, "Discovering");
}

void Bluetooth::search(bool on) {
  if (!tree_.bus() || !available()) return;
  tree_.bus()->call(method_call(kService, adapter(), kAdapter, on ? "StartDiscovery" : "StopDiscovery"),
                    [](DBusMessage *) {});  // "already" is fine, and the property tells
}

void Bluetooth::forget(const std::string &device) {
  if (!tree_.bus()) return;
  Message m = method_call(kService, adapter(), kAdapter, "RemoveDevice");
  if (!m || !valid_target(kService, device)) return;
  const char *path = device.c_str();
  dbus_message_append_args(m.get(), DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
  tree_.bus()->send(std::move(m));
}

std::vector<BluetoothDevice> Bluetooth::devices() const {
  std::vector<BluetoothDevice> out = all(true);
  std::ranges::stable_sort(out, [](const BluetoothDevice &a, const BluetoothDevice &b) {
    return a.connected != b.connected ? a.connected : a.name < b.name;
  });
  return out;
}

void Bluetooth::set_on(bool on) {
  if (tree_.bus()) tree_.bus()->send(set_property(kService, adapter(), kAdapter, "Powered", on));
}

void Bluetooth::connect(const std::string &device, bool on) {
  if (!tree_.bus()) return;
  failed_.clear();
  tree_.bus()->call(method_call(kService, device, kDevice, on ? "Connect" : "Disconnect"),
                    [this, device](DBusMessage *answer) {
                      if (answer) return;
                      failed_ = device;
                      changed_();
                    });
}

}  // namespace nde
