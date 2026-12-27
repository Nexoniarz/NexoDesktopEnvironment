// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Finding the window a notification came from, and going there.
#pragma once

#include <xcb/xcb.h>

#include <cstdint>
#include <memory>
#include <string>

#include "notification.hpp"

namespace nde {

// Has a connection of its own: windows vanish at any time, and errors about
// that must not reach the toolkit's.
class Windows {
 public:
  Windows();

  // The program's window, or XCB_WINDOW_NONE.
  xcb_window_t find(const Notification &n) const;
  // Asks the window manager to show it, on whatever workspace it is.
  void activate(xcb_window_t window) const;

 private:
  struct Disconnect {
    void operator()(xcb_connection_t *c) const noexcept { xcb_disconnect(c); }
  };
  xcb_atom_t atom(const char *name) const;
  std::string class_of(xcb_window_t w) const;

  std::unique_ptr<xcb_connection_t, Disconnect> conn_;
  xcb_window_t root_ = XCB_WINDOW_NONE;
  xcb_atom_t client_list_ = XCB_ATOM_NONE, pid_ = XCB_ATOM_NONE, active_ = XCB_ATOM_NONE;
};

}  // namespace nde
