// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Tells the taskbar about the notifications nobody has seen; see missed_names.hpp.
#pragma once

#include <functional>
#include <vector>

#include "dbus.hpp"
#include "notification.hpp"

namespace nde {

class MissedBus {
 public:
  struct Entry {
    const Notification *notification;
    bool waiting;  // it will still be shown
  };
  struct Handlers {
    std::function<std::vector<Entry>()> list;  // the newest first
    std::function<bool(std::uint32_t id, std::uint32_t time)> open;
    std::function<void(std::uint32_t)> forget;
    std::function<void()> clear;
  };

  // Throws std::runtime_error without a bus.
  explicit MissedBus(Handlers handlers);
  void send_changed();

 private:
  bool handle(DBusMessage *message);
  void send_list(DBusMessage *question);

  Handlers handlers_;
  DBus bus_;
};

}  // namespace nde
