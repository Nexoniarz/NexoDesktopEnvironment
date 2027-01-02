// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The controllers that are connected, and what is pressed on them. Where there
// is no evdev (see CMakeLists.txt) there are none.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "pad.hpp"

namespace nde {

class PadDevices {
 public:
  struct Handlers {
    std::function<void()> changed;  // one has come or gone
    std::function<void(const PadInfo &, const PadEvent &)> heard;
  };
  explicit PadDevices(Handlers handlers);
  ~PadDevices();
  PadDevices(const PadDevices &) = delete;
  PadDevices &operator=(const PadDevices &) = delete;

  std::vector<PadInfo> all() const;
  // Nobody else hears them then, such as a game behind the overlay. Those that read the
  // device in other ways than evdev still do.
  void grab(const std::string &id, bool on);

 private:
  struct Device;
  struct Link;
  void look();
  void open_device(const std::string &node, const PadInfo &info, bool xbox_codes);
  void read(int fd);
  void drop(int fd);
  void tell(const PadInfo &info, const std::vector<PadEvent> &events);
  void hear_line(const std::string &line);
  static void on_readable(int fd, void *self);
  static void on_change(int fd, void *self);
  static void on_script(void *self);

  const Handlers handlers_;
  std::vector<std::unique_ptr<Device>> devices_;
  std::unique_ptr<Link> link_;
};

}  // namespace nde
