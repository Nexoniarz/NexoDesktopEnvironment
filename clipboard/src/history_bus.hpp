// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The history on the session bus; see history_names.hpp.
#pragma once

#include <functional>

#include "dbus.hpp"
#include "history.hpp"

namespace nde {

class HistoryBus {
 public:
  struct Handlers {
    std::function<bool(std::uint32_t id, std::uint32_t time)> choose, choose_locations;
    std::function<void(std::uint32_t)> forget;
    std::function<void()> clear;
  };
  // Throws std::runtime_error without a bus.
  HistoryBus(const History &history, Handlers handlers);
  void send_changed();

 private:
  bool handle(DBusMessage *message);
  Message list(DBusMessage *question) const;
  Message picture(DBusMessage *question, std::uint32_t id) const;

  const History &history_;
  Handlers handlers_;
  DBus bus_;
};

}  // namespace nde
