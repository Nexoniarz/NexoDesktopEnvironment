// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Mice, touchpads and keyboards as the settings want them, also those that are
// plugged in later. What nobody has changed is left as the server has it.
#pragma once

#include <X11/Xlib.h>

#include <memory>
#include <set>
#include <string>

#include "store.hpp"

namespace nde {

class Input {
 public:
  explicit Input(const Store &store);
  ~Input();
  Input(const Input &) = delete;
  Input &operator=(const Input &) = delete;

  // Whether the setting is one of these; then it is put into effect.
  bool changed(const std::string &setting);

 private:
  bool wanted(const char *setting) const;
  void apply();
  void apply_pointer(int device);
  void apply_keyboard();
  void set_flag(int device, const char *property, bool on);
  static void on_event(int fd, void *self);
  static void on_apply(void *self);

  struct Close {
    void operator()(::Display *d) const { XCloseDisplay(d); }
  };
  const Store &store_;
  std::set<std::string> touched_;  // changed while we run: also when back at the default
  std::unique_ptr<::Display, Close> display_;
  int opcode_ = 0;
};

}  // namespace nde
