// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "bluetooth.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace nde {

namespace {
constexpr const char *kService = "org.bluez";
constexpr const char *kAdapter = "org.bluez.Adapter1";
constexpr const char *kDevice = "org.bluez.Device1";
constexpr const char *kBattery = "org.bluez.Battery1";
constexpr const char *kStrength = "RSSI";
constexpr std::int64_t kWeak = -80;  // dBm: from about there on, packets are lost
// Seconds. Most devices answer at once; BlueZ alone hears others, such as
// controllers with Bluetooth LE, only now and then unless it searches.
constexpr int kAlone = 3, kAskAgain = 8, kPatience = 40;
}  // namespace

Bluetooth::Bluetooth(std::function<void()> changed, Lost lost)
    : changed_(std::move(changed)), lost_(std::move(lost)),
      tree_(kService, "/", {.changed = [this] { look(); },
                            .now = [this](const std::string &path, const std::string &interface, const std::string &name,
                                          const Value &value) { heard(path, interface, name, value); },
                            .signal = [this](DBusMessage *signal) { hear_loss(signal); }}) {
  if (lost_ && tree_.bus())
    tree_.bus()->listen(std::string("type='signal',sender='") + kService + "',interface='" + kDevice + "',member='Disconnected'");
}

Bluetooth::~Bluetooth() {
  Ntk::remove_timeout(on_look, this);
  Ntk::remove_timeout(on_second, this);
}

void Bluetooth::look_soon() {  // the caller may be a button that `changed_` replaces
  if (!Ntk::has_timeout(on_look, this)) Ntk::add_timeout(0, on_look, this);
}

void Bluetooth::on_look(void *self) { static_cast<Bluetooth *>(self)->look(); }

void Bluetooth::look() {
  Seen now{available(), on(), searching(), visible(), name(), devices(), strangers()};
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

std::string Bluetooth::name() const {
  const Properties *p = tree_.find(adapter(), kAdapter);
  return p ? get<std::string>(*p, "Alias") : std::string();
}

bool Bluetooth::visible() const {
  const Properties *p = tree_.find(adapter(), kAdapter);
  return p && get<bool>(*p, "Discoverable");
}

void Bluetooth::rename(const std::string &name) {
  if (tree_.bus()) tree_.bus()->send(set_property(kService, adapter(), kAdapter, "Alias", name));
}

void Bluetooth::set_visible(bool visible) {
  if (tree_.bus()) tree_.bus()->send(set_property(kService, adapter(), kAdapter, "Discoverable", visible));
}

template <class T> void Bluetooth::set_device(const std::string &device, const char *name, const T &value) {
  if (tree_.bus()) tree_.bus()->send(set_property(kService, device, kDevice, name, value));
}

void Bluetooth::rename_device(const std::string &device, const std::string &name) { set_device(device, "Alias", name); }
void Bluetooth::set_trusted(const std::string &device, bool trusted) { set_device(device, "Trusted", trusted); }
void Bluetooth::set_blocked(const std::string &device, bool blocked) { set_device(device, "Blocked", blocked); }
void Bluetooth::set_wakes(const std::string &device, bool wakes) { set_device(device, "WakeAllowed", wakes); }

std::vector<BluetoothDevice> Bluetooth::all(bool paired) const {
  std::vector<BluetoothDevice> out;
  for (const auto &[path, interfaces] : tree_.all()) {
    const Properties *p = tree_.find(path, kDevice);
    if (!p || get<bool>(*p, "Paired") != paired) continue;
    BluetoothDevice device{.path = path,
                           .name = get<std::string>(*p, paired ? "Alias" : "Name"),
                           .icon = get<std::string>(*p, "Icon"),
                           .connected = get<bool>(*p, "Connected")};
    device.connecting = !device.connected && attempts_.contains(path);
    device.weak = paired && get<std::int64_t>(*p, kStrength) < kWeak;
    device.address = get<std::string>(*p, "Address");
    device.trusted = get<bool>(*p, "Trusted");
    device.blocked = get<bool>(*p, "Blocked");
    if (p->contains("WakeAllowed")) device.wakes = get<bool>(*p, "WakeAllowed");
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
  user_searches_ = on;
  if (!on && looks_) return;  // a device is still looked for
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
  if (on) {
    const Properties *p = tree_.find(device, kDevice);
    // Without that BlueZ refuses it when it comes back by itself.
    if (p && !get<bool>(*p, "Trusted")) tree_.bus()->send(set_property(kService, device, kDevice, "Trusted", true));
    return attempt(device);
  }
  end(device, true);
  tree_.bus()->call(method_call(kService, device, kDevice, "Disconnect"), [](DBusMessage *) {});  // the property tells
}

void Bluetooth::bring_back(const std::string &device) {
  if (tree_.bus()) attempt(device);
}

void Bluetooth::attempt(const std::string &device) {
  if (!attempts_.try_emplace(device).second) return;
  ask(device);
  if (!Ntk::has_timeout(on_second, this)) Ntk::add_timeout(1, on_second, this);
  look_soon();
}

void Bluetooth::ask(const std::string &device) {
  attempts_[device].asked = true;
  constexpr int kLongest = kPatience * 1000;
  tree_.bus()->call(method_call(kService, device, kDevice, "Connect"), [this, device](DBusMessage *answer) {
    const auto it = attempts_.find(device);
    if (it == attempts_.end()) return;
    it->second.asked = false;
    if (answer) end(device, true);
    else look_for_devices(true);  // and again when it is heard
  }, kLongest);
}

void Bluetooth::end(const std::string &device, bool worked) {
  if (!attempts_.erase(device)) return;
  if (attempts_.empty()) {
    Ntk::remove_timeout(on_second, this);
    look_for_devices(false);
  }
  if (!worked) {
    failed_ = device;
    seen_.reset();  // this is news too
  }
  look_soon();
}

// BlueZ counts searches by program: this ends only ours.
void Bluetooth::look_for_devices(bool on) {
  if (looks_ == on) return;
  looks_ = on;
  if (user_searches_ || !available()) return;
  tree_.bus()->call(method_call(kService, adapter(), kAdapter, on ? "StartDiscovery" : "StopDiscovery"), [](DBusMessage *) {});
}

void Bluetooth::on_second(void *data) {
  auto *self = static_cast<Bluetooth *>(data);
  Ntk::repeat_timeout(1, on_second, data);
  std::vector<std::string> late;
  for (auto &[device, attempt] : self->attempts_) {
    ++attempt.seconds;
    if (attempt.seconds >= kPatience || !self->on() || !self->tree_.find(device, kDevice)) late.push_back(device);
    else if (attempt.seconds == kAlone) self->look_for_devices(true);
    else if (!attempt.asked && attempt.seconds % kAskAgain == 0) self->ask(device);  // older ones are never heard, only reached
  }
  for (const std::string &device : late) {
    self->tree_.bus()->call(method_call(kService, device, kDevice, "Disconnect"), [](DBusMessage *) {});  // BlueZ gives up too
    self->end(device, false);
  }
}

void Bluetooth::heard(const std::string &path, const std::string &interface, const std::string &name, const Value &value) {
  if (interface != kDevice) return;
  const auto it = attempts_.find(path);
  if (it == attempts_.end()) return;
  const bool *yes = std::get_if<bool>(&value);
  if (name == "Connected" && yes && *yes) end(path, true);
  else if (name == kStrength) {
    look_soon();  // it is gone again as soon as the search ends
    if (!it->second.asked) ask(path);
  }
}

void Bluetooth::hear_loss(DBusMessage *signal) {
  const char *path = dbus_message_get_path(signal);
  DBusMessageIter it;
  if (!path || !dbus_message_is_signal(signal, kDevice, "Disconnected") || !dbus_message_iter_init(signal, &it)) return;
  const std::string why = read_string(&it);
  if (why == "org.bluez.Reason.Timeout" || why == "org.bluez.Reason.Unknown") lost_(path, Loss::Silent);
  else if (why == "org.bluez.Reason.Authentication") lost_(path, Loss::Refused);
  else if (why == "org.bluez.Reason.Remote") lost_(path, Loss::Ended);
  // The others are this computer's own: somebody has disconnected it, or it sleeps.
}

}  // namespace nde
