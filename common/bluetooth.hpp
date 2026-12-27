// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Bluetooth through BlueZ: on and off, the devices that are paired, and finding
// and pairing others.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "objects.hpp"

namespace nde {

struct BluetoothDevice {
  std::string path, name, icon;
  bool connected = false;
  int battery = -1;  // percent, if it says
  bool operator==(const BluetoothDevice &) const = default;
};

class Bluetooth {
 public:
  explicit Bluetooth(std::function<void()> changed);

  bool available() const { return !adapter().empty(); }
  bool on() const;
  std::vector<BluetoothDevice> devices() const;  // connected ones first
  std::vector<BluetoothDevice> strangers() const;  // not paired, with a name
  bool searching() const;
  const std::string &failed() const { return failed_; }  // the path of the last one that didn't work

  void set_on(bool on);
  void connect(const std::string &device, bool on);
  void search(bool on);  // ends by itself with this program
  void forget(const std::string &device);

 private:
  // What a search changes all the time, such as how strong the signals are, is
  // left out: nobody has to hear about that.
  struct Seen {
    bool available = false, on = false, searching = false;
    std::vector<BluetoothDevice> devices, strangers;
    bool operator==(const Seen &) const = default;
  };
  void look();
  std::string adapter() const;  // its path
  std::vector<BluetoothDevice> all(bool paired) const;

  std::function<void()> changed_;
  std::string failed_;
  std::optional<Seen> seen_;
  ObjectTree tree_;
};

}  // namespace nde
