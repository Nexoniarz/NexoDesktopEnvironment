// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Sleep, restart, shut down through logind (systemd or elogind), and log out.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "dbus.hpp"

namespace nde {

class Menu;

class Power {
 public:
  Power();
  struct Action {
    std::string name;
    std::vector<const char *> icons;  // the first that there is
    std::string question, yes;        // to be asked before; empty: nothing gets lost
    std::function<void()> press;
  };
  // What this system can do: most of it needs logind.
  std::vector<Action> all();
  // Only what is about the user: lock, switch, log out.
  std::vector<Action> session();
  static void add_to(Menu &menu, const std::vector<Action> &actions);

 private:
  std::vector<Action> lock();
  std::vector<Action> computer();
  std::vector<Action> leave();
  void ask(const char *method);
  void log_out();

  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
