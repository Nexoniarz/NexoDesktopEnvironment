// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// How full the batteries are: the computer's own, and those of mice, keyboards,
// headsets and whatever else tells. UPower knows them on Linux and the BSDs.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "objects.hpp"

namespace nde {

struct Battery {
  enum class Kind { Computer, Mouse, Keyboard, Touchpad, Headset, Phone, Tablet, Gamepad, Pen, Speaker, Other };

  std::string id;  // tells two of the same model apart
  Kind kind = Kind::Other;
  std::string name;  // the maker's; may be empty
  int percent = 0;
  bool charging = false;
  bool low = false;
  bool operator==(const Battery &) const = default;
};

class KernelBatteries;
class ReceiverBatteries;

// `known`, by the kernel's names, and those of `charged` that aren't in it.
std::vector<Battery> with_charged(std::map<std::string, Battery> known, const std::vector<Battery> &charged);

class Batteries {
 public:
  explicit Batteries(std::function<void()> changed);
  ~Batteries();
  Batteries(const Batteries &) = delete;
  Batteries &operator=(const Batteries &) = delete;

  std::vector<Battery> all() const;  // the computer's own first

 private:
  bool handle(DBusMessage *message);
  void load();
  void read(const std::string &path);

  std::function<void()> changed_;
  std::map<std::string, Properties> devices_;
  std::string owner_;  // UPower's unique name; signals of others don't count
  std::unique_ptr<DBus> bus_;
  std::unique_ptr<KernelBatteries> kernel_;
  std::unique_ptr<ReceiverBatteries> receivers_;
};

// Names of a symbol for it, best first.
std::vector<const char *> battery_icons(const Battery &battery);
std::string battery_name(const Battery &battery);
std::string battery_text(const Battery &battery);  // "82%, charging"

}  // namespace nde
