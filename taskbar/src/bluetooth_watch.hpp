// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Brings back Bluetooth devices whose connection broke, and says what happened.
#pragma once

#include <map>
#include <string>

#include "bluetooth.hpp"

namespace nde {

class BluetoothWatch {
 public:
  explicit BluetoothWatch(Bluetooth &bluetooth) : bluetooth_(bluetooth) {}
  ~BluetoothWatch();
  BluetoothWatch(const BluetoothWatch &) = delete;
  BluetoothWatch &operator=(const BluetoothWatch &) = delete;

  void look();  // when something has changed
  void lost(const std::string &device, Bluetooth::Loss why);

 private:
  struct Broken {
    bool tried = false, weak = false;
  };
  static void on_try(void *self);
  void tell(const BluetoothDevice &device, bool back, const Broken &how);

  Bluetooth &bluetooth_;
  std::map<std::string, int> batteries_;  // what they said last: a lost one says nothing
  std::map<std::string, Broken> broken_;
  std::map<std::string, long> told_;  // when it came back, in seconds of a clock that only goes on
};

}  // namespace nde
