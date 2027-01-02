// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What libudev gives, freed by itself. Only for files that are built with it.
#pragma once

#include <libudev.h>

#include <memory>
#include <string_view>

namespace nde {

template <auto Free>
struct UdevDeleter {
  template <typename T>
  void operator()(T *p) const noexcept { Free(p); }
};
using Udev = std::unique_ptr<udev, UdevDeleter<udev_unref>>;
using UdevMonitor = std::unique_ptr<udev_monitor, UdevDeleter<udev_monitor_unref>>;
using UdevDevice = std::unique_ptr<udev_device, UdevDeleter<udev_device_unref>>;
using UdevSearch = std::unique_ptr<udev_enumerate, UdevDeleter<udev_enumerate_unref>>;

inline std::string_view udev_text(const char *text) { return text ? text : ""; }

// Hears of changes to devices of this kind; nullptr if that can't be. `type` may be nullptr.
inline UdevMonitor udev_listen(udev *context, const char *subsystem, const char *type) {
  UdevMonitor monitor(context ? udev_monitor_new_from_netlink(context, "udev") : nullptr);
  if (!monitor || udev_monitor_filter_add_match_subsystem_devtype(monitor.get(), subsystem, type) < 0 ||
      udev_monitor_enable_receiving(monitor.get()) < 0)
    return nullptr;
  return monitor;
}

}  // namespace nde
