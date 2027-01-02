// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The backlight of a laptop. It is read from the kernel's files and set by
// logind, as only that one may; computers without either have none.
#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include "dbus.hpp"

namespace nde {

class Brightness {
 public:
  Brightness();

  void refresh();  // nobody tells about changes
  bool available() const { return most_ > 0; }
  int percent() const { return percent_; }
  void set_percent(int percent);

 private:
  std::filesystem::path device_;
  long most_ = 0;
  int percent_ = 0;
  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
