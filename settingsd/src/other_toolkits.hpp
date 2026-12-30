// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The look of the desktop for programs with GTK and Qt, while the session lasts.
#pragma once

#include <filesystem>
#include <functional>

#include "borrowed.hpp"
#include "cursors.hpp"
#include "dbus.hpp"
#include "store.hpp"
#include "xsettings.hpp"

namespace nde {

class OtherToolkits {
 public:
  explicit OtherToolkits(const Store &store);
  ~OtherToolkits();  // the user's files are as before again
  OtherToolkits(const OtherToolkits &) = delete;
  OtherToolkits &operator=(const OtherToolkits &) = delete;

  void show();  // the look and the settings as they are now
  void leave();

 private:
  void show_gtk();
  void show_colours(bool on);
  void show_qt();
  void tell_kde();

  const Store &store_;
  std::filesystem::path home_, config_;
  Borrowed borrowed_;
  XSettings xsettings_;
  Cursors cursors_;
  int scale_ = 100;          // percent
  bool told_scale_ = false;  // then also that it is the usual one again
  DBus bus_;
};

}  // namespace nde
