// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Pairs a Bluetooth device. BlueZ asks an "agent" what it needs to know from the
// user, such as whether both screens show the same number; this is one.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "dbus.hpp"

namespace nde {

class Pairing {
 public:
  enum class Asks {
    Nothing,
    Same,  // is `code` on the device too?
    Type,  // `code` has to be typed on the device
    Code   // for the code of the device
  };

  // `changed` when it asks something else, or is done.
  explicit Pairing(std::function<void()> changed);
  ~Pairing();
  Pairing(const Pairing &) = delete;
  Pairing &operator=(const Pairing &) = delete;

  void pair(const std::string &device);
  void cancel();
  void agree();                         // to Same
  void answer(const std::string &code);  // to Code

  const std::string &device() const { return device_; }  // its path while it is paired
  const std::string &failed() const { return failed_; }  // of the last one that couldn't be
  Asks asks() const { return asks_; }
  const std::string &code() const { return code_; }

 private:
  bool handle(DBusMessage *message);
  void ask(DBusMessage *message, Asks what, std::string code);
  void refuse();
  void finish(const std::string &device, bool worked);

  std::function<void()> changed_;
  std::string device_, failed_, code_;
  Asks asks_ = Asks::Nothing;
  Message question_;       // waits for our answer
  bool wants_number_ = false;  // that answer is a number, not a text
  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
