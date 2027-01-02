// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Says in the Osd, and with a sound, what has changed: how loud it is, whatever
// changed it, and networks, devices and disks that come and go.
#pragma once

#include <chrono>
#include <map>
#include <optional>
#include <string>

#include "drives.hpp"
#include "osd.hpp"
#include "quick_panel.hpp"
#include "usb_watch.hpp"

namespace nde {

class Changes {
 public:
  Changes(Sources &sources, Osd &osd);

  void look(bool panel_is_open);  // when a source has changed
  // A key has changed how loud it is, and has shown that: the sound server says it again.
  void level_was_shown();

 private:
  using Names = std::map<std::string, std::string>;  // of devices, by what stays the same

  void look_at_sound(bool panel_is_open);
  void look_at_network();
  void look_at_bluetooth();
  void look_at_drives();
  // What is new and what is gone. The first time nothing is.
  void compare(std::optional<Names> &before, Names now, const char *icon);
  void connected(const char *icon, const std::string &name);
  void disconnected(const char *icon, const std::string &name);

  Sources &sources_;
  Osd &osd_;
  std::optional<Sound::State> sound_;
  struct Net {
    Network::Link link;
    std::string name;
  };
  std::optional<Net> network_;
  std::optional<Names> bluetooth_, drive_names_;
  std::chrono::steady_clock::time_point level_shown_{};
  Drives drives_;  // these call the others
  UsbWatch usb_;
};

}  // namespace nde
