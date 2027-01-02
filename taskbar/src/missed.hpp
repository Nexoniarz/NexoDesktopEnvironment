// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The notifications nobody has seen, which nexo-notify keeps.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "dbus.hpp"

namespace nde {

struct Missed {
  std::uint32_t id = 0;
  std::string app, entry;  // its name, and its .desktop file without the ending
  std::string title, text;
  std::int64_t when = 0;   // seconds since 1970
  bool waiting = false;    // for the end of "do not disturb", or for room
};

class MissedNotifications {
 public:
  explicit MissedNotifications(std::function<void()> changed);

  const std::vector<Missed> &all() const { return all_; }  // the newest first
  bool has_new() const;  // since look_at_all()
  void look_at_all();
  // `gone` if the program has no window any more. `time` is that of the click.
  void open(std::uint32_t id, std::uint32_t time, std::function<void()> gone);
  void forget(std::uint32_t id);
  void clear();

 private:
  bool handle(DBusMessage *message);
  void load();
  void read(DBusMessage *answer);

  std::function<void()> changed_;
  std::vector<Missed> all_;
  std::vector<std::uint32_t> seen_;
  bool asking_ = false, ask_again_ = false;  // for the list
  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
