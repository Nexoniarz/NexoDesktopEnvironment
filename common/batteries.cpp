// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "batteries.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "i18n.hpp"
#include "kernel_batteries.hpp"
#include "receiver_batteries.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr const char *kService = "org.freedesktop.UPower";
constexpr const char *kPath = "/org/freedesktop/UPower";
constexpr const char *kDevice = "org.freedesktop.UPower.Device";
constexpr const char *kProperties = "org.freedesktop.DBus.Properties";
constexpr std::size_t kMostDevices = 64;

// UpDeviceKind, UpDeviceState and UpDeviceLevel in UPower's documentation.
constexpr std::int64_t kLinePower = 1, kBattery = 2;
constexpr std::int64_t kCharging = 1, kFull = 4, kPendingCharge = 5;
constexpr std::int64_t kLowWarning = 3;

Battery::Kind kind_of(std::int64_t type) {
  using enum Battery::Kind;
  switch (type) {
    case kBattery:
    case 3: return Computer;  // 3: an uninterruptible supply
    case 5: return Mouse;
    case 6: return Keyboard;
    case 7:
    case 8:
    case 9: return Phone;  // also players and organizers
    case 10: return Tablet;
    case 12: return Gamepad;
    case 13: return Pen;
    case 14: return Touchpad;
    case 17:
    case 19: return Headset;
    case 18: return Speaker;
    default: return Other;
  }
}

}  // namespace

Batteries::Batteries(std::function<void()> changed) : changed_(std::move(changed)) {
  kernel_ = std::make_unique<KernelBatteries>([this] { changed_(); });
  receivers_ = std::make_unique<ReceiverBatteries>([this] { changed_(); });
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SYSTEM, [this](DBusMessage *m) { return handle(m); });
  } catch (const std::runtime_error &) {
    return;
  }
  const std::string service = kService;
  bus_->listen("type='signal',sender='" + service + "'");
  bus_->listen("type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" + service + "'");
  load();
}

Batteries::~Batteries() = default;

void Batteries::load() {
  // The bus starts UPower for this if it has to: it is there to be asked.
  bus_->call(method_call(kService, kPath, kService, "EnumerateDevices"), [this](DBusMessage *answer) {
    devices_.clear();
    owner_.clear();
    DBusMessageIter it;
    if (answer && dbus_message_iter_init(answer, &it)) {
      const char *sender = dbus_message_get_sender(answer);
      owner_ = sender ? sender : "";
      const Value paths = read_value(&it);
      if (const auto *list = std::get_if<std::vector<std::string>>(&paths))
        for (const std::string &path : *list) read(path);
    }
    changed_();
  });
}

void Batteries::read(const std::string &path) {
  if (devices_.size() >= kMostDevices) return;
  Message ask = method_call(kService, path, kProperties, "GetAll");
  const char *interface = kDevice;
  if (ask) dbus_message_append_args(ask.get(), DBUS_TYPE_STRING, &interface, DBUS_TYPE_INVALID);
  bus_->call(std::move(ask), [this, path](DBusMessage *answer) {
    DBusMessageIter it;
    if (!answer || !dbus_message_iter_init(answer, &it)) return;
    Properties &into = devices_[path];
    read_dict(&it, [&into](const std::string &name, DBusMessageIter *value) { into[name] = read_value(value); });
    changed_();
  });
}

bool Batteries::handle(DBusMessage *message) {
  if (dbus_message_is_signal(message, "org.freedesktop.DBus", "NameOwnerChanged") &&
      dbus_message_has_sender(message, "org.freedesktop.DBus")) {
    const char *name = nullptr, *before = nullptr, *after = nullptr;
    if (!dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &before,
                               DBUS_TYPE_STRING, &after, DBUS_TYPE_INVALID))
      return true;
    if (*after) {
      load();
    } else {
      devices_.clear();
      owner_.clear();
      changed_();
    }
    return true;
  }
  const char *sender = dbus_message_get_sender(message);
  DBusMessageIter it;
  if (!sender || owner_ != sender || !dbus_message_iter_init(message, &it)) return false;
  if (dbus_message_is_signal(message, kService, "DeviceAdded")) {
    read(read_string(&it));
  } else if (dbus_message_is_signal(message, kService, "DeviceRemoved")) {
    devices_.erase(read_string(&it));
    changed_();
  } else if (dbus_message_is_signal(message, kProperties, "PropertiesChanged")) {
    const char *path = dbus_message_get_path(message);
    const auto device = devices_.find(path ? path : "");
    if (device == devices_.end() || read_string(&it) != kDevice || !dbus_message_iter_next(&it)) return true;
    read_dict(&it, [&](const std::string &name, DBusMessageIter *value) {
      device->second[name] = read_value(value);
    });
    changed_();
  } else {
    return false;
  }
  return true;
}

std::vector<Battery> Batteries::all() const {
  std::map<std::string, Battery> known;
  for (const auto &[path, p] : devices_) {
    const std::int64_t type = get<std::int64_t>(p, "Type");
    if (type == kLinePower || type == 0 || !get<bool>(p, "IsPresent", true)) continue;
    const std::int64_t state = get<std::int64_t>(p, "State");
    constexpr std::int64_t kWhole = 100;
    Battery battery{.id = path,
                    .kind = kind_of(type),
                    .name = get<std::string>(p, "Model"),
                    .percent = static_cast<int>(std::clamp<std::int64_t>(get<std::int64_t>(p, "Percentage"), 0, kWhole)),
                    .charging = state == kCharging || state == kFull || state == kPendingCharge,
                    .low = get<std::int64_t>(p, "WarningLevel") >= kLowWarning};
    // That of a mouse is a "battery" too where only the kernel tells of it.
    if (battery.kind == Battery::Kind::Computer && !get<bool>(p, "PowerSupply", true))
      battery.kind = Battery::Kind::Other;
    // Its last part, for some are whole paths; "" for none.
    std::string native = get<std::string>(p, "NativePath");
    native.erase(0, native.rfind('/') + 1);
    known.emplace(native.empty() ? path : native, std::move(battery));
  }
  for (Battery &battery : receivers_->all()) known.emplace(battery.id, std::move(battery));
  return with_charged(std::move(known), kernel_->charged());
}

std::vector<Battery> with_charged(std::map<std::string, Battery> known, const std::vector<Battery> &charged) {
  for (const Battery &battery : charged) known.emplace(battery.id, battery);  // UPower knows more, such as when it is low
  std::vector<Battery> out;
  for (auto &[name, battery] : known) out.push_back(std::move(battery));
  std::ranges::stable_sort(out, [](const Battery &a, const Battery &b) {
    return a.kind != b.kind ? a.kind < b.kind : a.name < b.name;
  });
  return out;
}

std::vector<const char *> battery_icons(const Battery &battery) {
  using enum Battery::Kind;
  switch (battery.kind) {
    case Computer:
      if (battery.charging) return {"battery-full-charging-symbolic", "battery-symbolic"};
      if (battery.low) return {"battery-caution-symbolic", "battery-low-symbolic", "battery-symbolic"};
      return {battery.percent > 60 ? "battery-full-symbolic" : battery.percent > 30 ? "battery-good-symbolic"
                                                                                   : "battery-low-symbolic",
              "battery-symbolic"};
    case Mouse: return {"input-mouse-symbolic"};
    case Keyboard: return {"input-keyboard-symbolic"};
    case Touchpad: return {"input-touchpad-symbolic", "input-mouse-symbolic"};
    case Headset: return {"audio-headphones-symbolic", "audio-headset-symbolic"};
    case Phone: return {"phone-symbolic"};
    case Tablet:
    case Pen: return {"input-tablet-symbolic"};
    case Gamepad: return {"input-gaming-symbolic"};
    case Speaker: return {"audio-speakers-symbolic", "audio-volume-high-symbolic"};
    case Other: break;
  }
  return {"battery-symbolic", "battery-full-symbolic"};
}

std::string battery_name(const Battery &battery) {
  if (!battery.name.empty()) return printable(battery.name);
  using enum Battery::Kind;
  switch (battery.kind) {
    case Computer: return _("Battery");
    case Mouse: return _("Mouse");
    case Keyboard: return _("Keyboard");
    case Touchpad: return _("Touchpad");
    case Headset: return _("Headphones");
    case Phone: return _("Phone");
    case Tablet: return _("Tablet");
    case Gamepad: return _("Gamepad");
    case Pen: return _("Pen");
    case Speaker: return _("Speaker");
    case Other: break;
  }
  return _("Device");
}

std::string battery_text(const Battery &battery) {
  return format(battery.charging ? _("%d%%, charging") : _("%d%%"), battery.percent);
}

}  // namespace nde
