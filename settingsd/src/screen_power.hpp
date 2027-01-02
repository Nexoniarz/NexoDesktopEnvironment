// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// When the screen goes dark by itself, and programs that ask that it doesn't:
// players of films do so over the bus, as org.freedesktop.ScreenSaver.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "dbus.hpp"
#include "x11.hpp"

namespace nde {

class ScreenPower {
 public:
  ScreenPower();
  ~ScreenPower();  // all as it was before
  ScreenPower(const ScreenPower &) = delete;
  ScreenPower &operator=(const ScreenPower &) = delete;

  void set(std::uint32_t minutes);  // 0: never

 private:
  struct Times {
    bool on = false;  // DPMS
    std::uint16_t standby = 0, suspend = 0, off = 0;
    std::int16_t saver = 0, interval = 0;
    std::uint8_t blanking = 0, exposures = 0;
  };
  Times read() const;
  void write(const Times &times) const;
  bool handle(DBusMessage *message);
  void keep_awake();  // as long as somebody asks for it
  static void on_time(void *self);

  X11 x_;
  bool has_dpms_ = false;
  std::optional<Times> before_;
  struct Wish {
    std::string program;  // its name on the bus
  };
  std::map<std::uint32_t, Wish> wishes_;
  std::uint32_t last_ = 0;
  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
