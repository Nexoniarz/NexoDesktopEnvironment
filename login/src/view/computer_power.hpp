// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Sleep, restart and shut down, as far as the system allows it here (logind,
// or ConsoleKit2 and elogind with the same interface).
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "dbus.hpp"
#include "login_view.hpp"

namespace nexo {

class ComputerPower {
 public:
  // `changed` when it is known what is allowed; `refused` when it didn't work.
  // With `only_sleep` the rest isn't offered: somebody's programs are running.
  ComputerPower(bool only_sleep, std::function<void()> changed, std::function<void()> refused);
  std::vector<PowerKey> keys() const;

 private:
  struct Action {
    const char *method;
    bool allowed = false;
  };
  void ask(std::size_t action);
  void act(const char *method) const;

  std::function<void()> changed_, refused_;
  std::vector<Action> actions_;
  std::unique_ptr<nde::DBus> bus_;
};

}  // namespace nexo
