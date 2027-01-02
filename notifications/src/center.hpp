// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Keeps the notifications: which are on the screen and where, which wait for
// room, and when each one goes.
#pragma once

#include <deque>
#include <set>
#include <string>
#include <vector>

#include "bus.hpp"
#include "missed_bus.hpp"
#include "popup.hpp"
#include "senders.hpp"
#include "windows.hpp"

namespace nde {

class Center {
 public:
  Center();
  ~Center();
  Center(const Center &) = delete;
  Center &operator=(const Center &) = delete;

  void connect(Bus *bus, MissedBus *missed) {
    bus_ = bus;
    missed_bus_ = missed;
  }
  std::uint32_t notify(Notification n, std::uint32_t replaces);
  bool close(std::uint32_t id, CloseReason reason);
  // While it is quiet only critical ones show; the others wait.
  void quiet(bool on);
  // Programs whose notifications aren't shown nor kept, by their sender_key().
  void mute(std::set<std::string> keys);

  // Those nobody has seen: whose time was up, and those that wait.
  std::vector<MissedBus::Entry> missed() const;
  bool open_missed(std::uint32_t id, std::uint32_t time);  // false: its program has no window
  void forget(std::uint32_t id);
  void forget_all();

 private:
  void show_next();
  bool is_muted(const Notification &n) const;
  void remember_sender(const Notification &n);
  std::uint32_t next_id();
  void close_later(std::uint32_t id);
  static void on_later(void *self);
  void arrange();
  void open(Popup &popup);
  void act(Popup &popup, const std::string &key);
  void tell_program(std::uint32_t id, const std::string &key, std::uint32_t time);
  void keep(Notification n);
  void missed_changed();
  void start_timer(Popup &popup);
  static void on_timer(void *popup);

  Bus *bus_ = nullptr;
  MissedBus *missed_bus_ = nullptr;
  Windows windows_;
  Popup::Handlers handlers_;
  std::vector<Popup *> shown_;  // top to bottom; NTK deletes them, see close()
  std::deque<Notification> waiting_;
  std::deque<Notification> missed_;  // the oldest first; only in memory
  std::uint32_t last_id_ = 0;
  bool quiet_ = false;
  std::set<std::string> muted_;
  std::vector<std::uint32_t> later_;  // to be told as closed
  std::vector<Sender> senders_ = read_senders();
};

}  // namespace nde
