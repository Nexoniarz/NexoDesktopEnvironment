// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The settings on the session bus: org.nexodesktop.Settings, with the usual
// org.freedesktop.DBus.Properties, so any program can read, set and follow them.
#pragma once

#include <functional>

#include "dbus.hpp"
#include "store.hpp"

namespace nde {

class Service {
 public:
  // `changed` gets the name of the setting; `lost` comes when the bus is gone.
  // Throws std::runtime_error without a bus or when another one runs.
  Service(Store &store, std::function<void(const std::string &)> changed,
          std::function<void()> lost);

 private:
  bool handle(DBusMessage *message);
  void get(DBusMessage *message);
  void get_all(DBusMessage *message);
  void set(DBusMessage *message);
  void introspect(DBusMessage *message);
  void error(DBusMessage *to, const char *name, const char *text);

  Store &store_;
  std::function<void(const std::string &)> changed_;
  std::function<void()> lost_;
  DBus bus_;
};

}  // namespace nde
