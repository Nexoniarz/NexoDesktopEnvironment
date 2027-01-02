// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "brightness.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace nde {

namespace {

long read_number(const std::filesystem::path &file) {
  long value = 0;
  std::ifstream in(file);
  return in >> value ? value : 0;
}

}  // namespace

Brightness::Brightness() {
  const char *other = std::getenv("NDE_BACKLIGHT_DIR");  // for the tests
  const std::filesystem::path folder = other ? other : "/sys/class/backlight";
  std::error_code error;
  for (const auto &entry : std::filesystem::directory_iterator(folder, error)) {
    device_ = entry.path();
    break;
  }
  if (device_.empty()) return;
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SYSTEM, [](DBusMessage *) { return false; });
  } catch (const std::runtime_error &) {
    return;  // it could be seen, but not set
  }
  refresh();
}

void Brightness::refresh() {
  if (!bus_) return;
  most_ = read_number(device_ / "max_brightness");
  if (most_ > 0)
    percent_ = static_cast<int>(std::lround(100.0 * static_cast<double>(read_number(device_ / "brightness")) /
                                            static_cast<double>(most_)));
}

void Brightness::set_percent(int percent) {
  if (!available()) return;
  constexpr int kLeast = 2;  // never a black screen
  percent_ = std::clamp(percent, kLeast, 100);
  Message m = method_call("org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
                          "org.freedesktop.login1.Session", "SetBrightness");
  if (!m) return;
  const char *subsystem = "backlight";
  const std::string text = device_.filename().string();
  const char *name = text.c_str();
  const auto value = static_cast<dbus_uint32_t>(std::max(
      std::lround(static_cast<double>(most_) * percent_ / 100.0), 1L));
  dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &subsystem, DBUS_TYPE_STRING, &name,
                           DBUS_TYPE_UINT32, &value, DBUS_TYPE_INVALID);
  bus_->send(std::move(m));
}

}  // namespace nde
