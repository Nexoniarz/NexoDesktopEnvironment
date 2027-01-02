// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "kernel_batteries.hpp"

#include <utility>

#ifdef NDE_HAS_UDEV
#include <NTK/Ntk.H>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <optional>
#include <string_view>

#include "udev.hpp"
#endif

namespace nde {

#ifdef NDE_HAS_UDEV

namespace {

constexpr const char *kSubsystem = "power_supply";

std::string_view property(udev_device *device, const char *name) {
  return udev_text(udev_device_get_property_value(device, name));
}

std::optional<int> percent_of(std::string_view text) {
  constexpr int kWhole = 100;
  int value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
  return std::clamp(value, 0, kWhole);
}

// udev knows what the inputs of the device are, which are beside the battery.
Battery::Kind kind_of(udev *context, udev_device *battery) {
  udev_device *const device = udev_device_get_parent(battery);  // it belongs to the battery
  const UdevSearch search(udev_enumerate_new(context));
  if (!device || !search || udev_enumerate_add_match_parent(search.get(), device) < 0 ||
      udev_enumerate_add_match_subsystem(search.get(), "input") < 0 || udev_enumerate_scan_devices(search.get()) < 0)
    return Battery::Kind::Other;
  bool mouse = false, keyboard = false;
  udev_list_entry *entry = nullptr;
  udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(search.get())) {
    const UdevDevice input(udev_device_new_from_syspath(context, udev_list_entry_get_name(entry)));
    if (!input) continue;
    if (property(input.get(), "ID_INPUT_JOYSTICK") == "1") return Battery::Kind::Gamepad;
    if (property(input.get(), "ID_INPUT_TOUCHPAD") == "1") return Battery::Kind::Touchpad;
    if (property(input.get(), "ID_INPUT_TABLET") == "1") return Battery::Kind::Tablet;
    mouse = mouse || property(input.get(), "ID_INPUT_MOUSE") == "1";
    keyboard = keyboard || property(input.get(), "ID_INPUT_KEYBOARD") == "1";
  }
  // Mice for games have keys as well.
  return mouse ? Battery::Kind::Mouse : keyboard ? Battery::Kind::Keyboard : Battery::Kind::Other;
}

}  // namespace

struct KernelBatteries::Link {
  Udev context{udev_new()};
  UdevMonitor monitor = udev_listen(context.get(), kSubsystem, nullptr);  // goes before the context
  int fd = -1;
};

KernelBatteries::KernelBatteries(std::function<void()> changed) : changed_(std::move(changed)), link_(std::make_unique<Link>()) {
  if (!link_->monitor || std::getenv("NDE_NO_KERNEL_BATTERIES")) return;  // for the tests: a mouse may be charging
  read();
  link_->fd = udev_monitor_get_fd(link_->monitor.get());
  if (link_->fd >= 0) Ntk::add_fd(link_->fd, NTK_READ, on_readable, this);
}

KernelBatteries::~KernelBatteries() {
  if (link_->fd >= 0) Ntk::remove_fd(link_->fd);
}

void KernelBatteries::read() {
  charged_.clear();
  udev *const context = link_->context.get();
  const UdevSearch search(udev_enumerate_new(context));
  // Not the computer's own.
  if (!search || udev_enumerate_add_match_subsystem(search.get(), kSubsystem) < 0 ||
      udev_enumerate_add_match_property(search.get(), "POWER_SUPPLY_SCOPE", "Device") < 0 || udev_enumerate_scan_devices(search.get()) < 0)
    return;
  udev_list_entry *entry = nullptr;
  udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(search.get())) {
    const UdevDevice device(udev_device_new_from_syspath(context, udev_list_entry_get_name(entry)));
    if (!device) continue;
    const std::string_view status = property(device.get(), "POWER_SUPPLY_STATUS");
    const std::optional<int> percent = percent_of(property(device.get(), "POWER_SUPPLY_CAPACITY"));
    if (!percent || (status != "Charging" && status != "Full")) continue;
    charged_.push_back({.id = std::string(udev_text(udev_device_get_sysname(device.get()))),
                        .kind = kind_of(context, device.get()),
                        .name = std::string(property(device.get(), "POWER_SUPPLY_MODEL_NAME")),
                        .percent = *percent,
                        .charging = true});
  }
}

void KernelBatteries::on_readable(int, void *data) {
  auto *self = static_cast<KernelBatteries *>(data);
  const UdevDevice device(udev_monitor_receive_device(self->link_->monitor.get()));
  if (!device) return;
  const std::vector<Battery> before = self->charged_;
  self->read();
  if (self->charged_ != before) self->changed_();
}

#else

struct KernelBatteries::Link {};
KernelBatteries::KernelBatteries(std::function<void()> changed) : changed_(std::move(changed)) {}
KernelBatteries::~KernelBatteries() = default;

#endif

}  // namespace nde
