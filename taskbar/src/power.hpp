// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Sleep, restart, shut down through logind (systemd or elogind), and log out.
#pragma once

#include <functional>
#include <memory>

#include "dbus.hpp"

namespace nde {

class Menu;

class Power {
 public:
  Power();
  // What this system can do: most of it needs logind.
  void add_to(Menu &menu);

 private:
  void add_computer(Menu &menu);
  void ask(const char *method, bool interactive);
  void log_out();

  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
