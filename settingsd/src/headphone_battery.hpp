// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Headphones by Edifier tell how full their battery is only in the maker's own
// way. This asks them, and gives the answer to BlueZ: UPower and all programs
// have it from there, as from any other headphones.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "dbus.hpp"
#include "objects.hpp"

namespace nde {

class HeadphoneBattery {
 public:
  HeadphoneBattery();  // throws std::runtime_error without a system bus
  ~HeadphoneBattery();
  HeadphoneBattery(const HeadphoneBattery &) = delete;
  HeadphoneBattery &operator=(const HeadphoneBattery &) = delete;

 private:
  bool handle(DBusMessage *message);
  void devices_changed();
  void ask_all();
  void connected(DBusMessage *message);  // BlueZ gives the connection
  void hang_up();
  void read();
  void give(const std::string &device, int percent);
  void take_back(const std::string &device);
  Message list_of_batteries(DBusMessage *question) const;
  static void on_ask(void *self);
  static void on_silence(void *self);
  static void on_readable(int fd, void *self);

  DBus bus_;
  ObjectTree tree_;
  bool registered_ = false;                      // with the BlueZ that runs now
  std::map<std::string, std::optional<int>> headphones_;  // those that are connected, with what they have told
  std::string adapter_;                          // that knows us as one who tells of batteries
  int fd_ = -1;
  std::string asked_, received_;
};

}  // namespace nde
