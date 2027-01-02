// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// USB devices that are plugged in and pulled out, through libudev. Where NDE was
// built without it, nothing is told. Disks are left to Drives, which knows their names.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>

struct udev_device;

namespace nde {

class UsbWatch {
 public:
  explicit UsbWatch(std::function<void(const std::string &name, bool there)> changed);
  ~UsbWatch();
  UsbWatch(const UsbWatch &) = delete;
  UsbWatch &operator=(const UsbWatch &) = delete;

 private:
  struct Link;
  void find_all();
  void add(udev_device *device, bool tell);
  static void on_readable(int fd, void *self);

  std::function<void(const std::string &, bool)> changed_;
  std::map<std::string, std::string> names_;  // by their paths: one that is gone can't be asked
  std::unique_ptr<Link> link_;
};

}  // namespace nde
