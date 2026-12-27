// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Keeps the notifications: which are on the screen and where, which wait for
// room, and when each one goes.
#pragma once

#include <deque>
#include <vector>

#include "bus.hpp"
#include "popup.hpp"
#include "windows.hpp"

namespace nde {

class Center {
 public:
  Center();
  ~Center();
  Center(const Center &) = delete;
  Center &operator=(const Center &) = delete;

  void connect(Bus *bus) { bus_ = bus; }
  std::uint32_t notify(Notification n, std::uint32_t replaces);
  bool close(std::uint32_t id, CloseReason reason);
  // While it is quiet only critical ones show; the others wait.
  void quiet(bool on);

 private:
  void show_next();
  void arrange();
  void open(Popup &popup);
  void act(Popup &popup, const std::string &key);
  void start_timer(Popup &popup);
  static void on_timer(void *popup);

  Bus *bus_ = nullptr;
  Windows windows_;
  Popup::Handlers handlers_;
  std::vector<Popup *> shown_;  // top to bottom; NTK deletes them, see close()
  std::deque<Notification> waiting_;
  std::uint32_t last_id_ = 0;
  bool quiet_ = false;
};

}  // namespace nde
