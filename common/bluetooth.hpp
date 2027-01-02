// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Bluetooth through BlueZ: on and off, the devices that are paired, and finding
// and pairing others.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "objects.hpp"

namespace nde {

struct BluetoothDevice {
  std::string path, name, icon;
  bool connected = false;
  int battery = -1;  // percent, if it says
  bool connecting = false;  // we are trying to
  bool weak = false;        // its signal, as far as a search has heard it
  bool operator==(const BluetoothDevice &) const = default;
};

class Bluetooth {
 public:
  enum class Loss { Silent, Refused, Ended };  // it stopped answering, needs pairing again, or has ended it itself
  using Lost = std::function<void(const std::string &device, Loss why)>;

  // `lost` for a connection that ended without this computer wanting it.
  explicit Bluetooth(std::function<void()> changed, Lost lost = {});
  ~Bluetooth();
  Bluetooth(const Bluetooth &) = delete;
  Bluetooth &operator=(const Bluetooth &) = delete;

  bool available() const { return !adapter().empty(); }
  bool on() const;
  std::vector<BluetoothDevice> devices() const;  // connected ones first
  std::vector<BluetoothDevice> strangers() const;  // not paired, with a name
  bool searching() const;
  const std::string &failed() const { return failed_; }  // the path of the last one that didn't work

  void set_on(bool on);
  // Looks for the device too if it doesn't answer at once, and tries again when
  // it is there. From then on it may connect by itself.
  void connect(const std::string &device, bool on);
  void bring_back(const std::string &device);  // the same after a loss, and nothing changes for later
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
  // To connect to one that may have to be found first.
  struct Attempt {
    bool asked = false;  // BlueZ is at it
    int seconds = 0;
  };
  void look();
  void look_soon();
  void attempt(const std::string &device);
  void ask(const std::string &device);
  void end(const std::string &device, bool worked);
  void look_for_devices(bool on);
  void heard(const std::string &path, const std::string &interface, const std::string &name, const Value &value);
  void hear_loss(DBusMessage *signal);
  static void on_look(void *self);
  static void on_second(void *self);
  std::string adapter() const;  // its path
  std::vector<BluetoothDevice> all(bool paired) const;

  std::function<void()> changed_;
  Lost lost_;
  std::map<std::string, Attempt> attempts_;
  bool looks_ = false, user_searches_ = false;
  std::string failed_;
  std::optional<Seen> seen_;
  ObjectTree tree_;
};

}  // namespace nde
