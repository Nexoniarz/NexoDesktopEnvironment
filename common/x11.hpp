// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A connection to the X server for looking at the windows of other programs.
// It is not the toolkit's: windows vanish at any time, and errors about that
// must not reach the toolkit.
#pragma once

#include <xcb/xcb.h>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace nde {

struct FreeReply {
  void operator()(void *p) const noexcept { std::free(p); }
};
template <typename T>
using Reply = std::unique_ptr<T, FreeReply>;

std::string lower(std::string s);  // ASCII only

class X11 {
 public:
  X11();

  bool ok() const { return root_ != XCB_WINDOW_NONE && !xcb_connection_has_error(conn_.get()); }
  xcb_connection_t *conn() const { return conn_.get(); }
  xcb_window_t root() const { return root_; }

  xcb_atom_t atom(const char *name) const;
  // A property of 32-bit values, at most `max` of them.
  std::vector<std::uint32_t> values(xcb_window_t w, xcb_atom_t property, xcb_atom_t type,
                                    std::uint32_t max) const;
  std::string text(xcb_window_t w, xcb_atom_t property) const;

  struct Class {
    std::string instance, name;
  };
  Class class_of(xcb_window_t w) const;

  // Asks the window manager for something, with a message about `w`.
  void ask(xcb_window_t w, xcb_atom_t type, const std::array<std::uint32_t, 5> &data) const;
  // Shows the window, on whatever workspace it is.
  void activate(xcb_window_t w) const;

 private:
  struct Disconnect {
    void operator()(xcb_connection_t *c) const noexcept { xcb_disconnect(c); }
  };
  std::unique_ptr<xcb_connection_t, Disconnect> conn_;
  xcb_window_t root_ = XCB_WINDOW_NONE;
  xcb_atom_t active_window_ = XCB_ATOM_NONE;
};

}  // namespace nde
