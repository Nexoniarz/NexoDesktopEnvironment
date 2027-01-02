// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Finding the window a notification came from.
#pragma once

#include "notification.hpp"
#include "x11.hpp"

namespace nde {

class Windows {
 public:
  Windows();

  // The program's window, or XCB_WINDOW_NONE.
  xcb_window_t find(const Notification &n) const;
  void activate(xcb_window_t window) const { x_.activate(window); }

 private:
  X11 x_;
  xcb_atom_t client_list_ = XCB_ATOM_NONE, pid_ = XCB_ATOM_NONE;
};

}  // namespace nde
