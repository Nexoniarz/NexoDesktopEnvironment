// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Batteries of devices as the kernel tells of them, through libudev; none where
// NDE was built without it. UPower forgets a mouse while it is charged with a
// cable: its radio is off then, and the kernel calls it offline, but charging.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "batteries.hpp"

namespace nde {

class KernelBatteries {
 public:
  explicit KernelBatteries(std::function<void()> changed);
  ~KernelBatteries();
  KernelBatteries(const KernelBatteries &) = delete;
  KernelBatteries &operator=(const KernelBatteries &) = delete;

  // Those that are charged now. Their ids are the kernel's names, "hidpp_battery_0",
  // which UPower has as NativePath.
  const std::vector<Battery> &charged() const { return charged_; }

 private:
  struct Link;
  void read();
  static void on_readable(int fd, void *self);

  std::function<void()> changed_;
  std::vector<Battery> charged_;
  std::unique_ptr<Link> link_;
};

}  // namespace nde
