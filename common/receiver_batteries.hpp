// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Batteries of keyboards and mice behind a Logi Bolt receiver, which the kernel
// doesn't tell of. Needs the rule in common/data for udev, or the receiver is
// only for root; there is nothing then, nor where NDE was built without udev.
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "batteries.hpp"

namespace nde {

class ReceiverBatteries {
 public:
  explicit ReceiverBatteries(std::function<void()> changed);
  ~ReceiverBatteries();
  ReceiverBatteries(const ReceiverBatteries &) = delete;
  ReceiverBatteries &operator=(const ReceiverBatteries &) = delete;

  std::vector<Battery> all() const;

 private:
  struct Link;
  void look();  // for receivers, and asks them
  void tell();
  static void on_look(void *self);
  static void on_silence(void *link);
  static void on_readable(int fd, void *link);

  std::function<void()> changed_;
  std::vector<std::unique_ptr<Link>> links_;
  std::vector<Battery> told_;
};

}  // namespace nde
