// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Sleep, restart, shut down and log out, through logind (systemd or elogind).
#pragma once

#include <functional>
#include <memory>

#include "dbus.hpp"

namespace nde {

class Menu;

class Power {
 public:
  Power();
  // Nothing without logind.
  void add_to(Menu &menu);

 private:
  void ask(const char *method, bool interactive);
  void log_out();

  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
