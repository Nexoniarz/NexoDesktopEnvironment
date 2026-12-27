// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Bluetooth through BlueZ: on and off, and the devices that are paired.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "objects.hpp"

namespace nde {

struct BluetoothDevice {
  std::string path, name, icon;
  bool connected = false;
  int battery = -1;  // percent, if it says
};

class Bluetooth {
 public:
  explicit Bluetooth(std::function<void()> changed);

  bool available() const { return !adapter().empty(); }
  bool on() const;
  std::vector<BluetoothDevice> devices() const;  // connected ones first
  const std::string &failed() const { return failed_; }  // the path of the last one that didn't work

  void set_on(bool on);
  void connect(const std::string &device, bool on);

 private:
  std::string adapter() const;  // its path

  std::function<void()> changed_;
  std::string failed_;
  ObjectTree tree_;
};

}  // namespace nde
