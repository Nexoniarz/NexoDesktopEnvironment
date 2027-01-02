// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The icons of older programs, which are windows (System Tray Protocol
// 0.4 and XEmbed 0.5). They get clicks themselves.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "x11.hpp"

namespace nde {

class EmbeddedTray {
 public:
  explicit EmbeddedTray(std::function<void()> changed);
  ~EmbeddedTray();
  EmbeddedTray(const EmbeddedTray &) = delete;
  EmbeddedTray &operator=(const EmbeddedTray &) = delete;

  // The bar's window and its colour (0xRRGGBB); programs come once this is known.
  void open(xcb_window_t bar, std::uint32_t background);
  int count() const;  // icons that want to be seen
  // In pixels of the bar's window; hidden ones have no size.
  void place(int index, int x, int y, int size);

 private:
  struct Icon {
    xcb_window_t window, holder;  // the holder is ours, inside the bar
    bool visible;
    int size;
  };
  static void on_readable(int, void *self);
  void drain();
  void add(xcb_window_t window);
  void remove(xcb_window_t window);
  bool wants_to_be_seen(xcb_window_t window) const;
  void fit(const Icon &icon) const;

  X11 x_;
  xcb_window_t bar_ = XCB_WINDOW_NONE, owner_ = XCB_WINDOW_NONE;
  xcb_atom_t selection_ = XCB_ATOM_NONE, opcode_ = XCB_ATOM_NONE, info_ = XCB_ATOM_NONE,
             xembed_ = XCB_ATOM_NONE;
  std::uint32_t background_ = 0;
  std::vector<Icon> icons_;
  std::function<void()> changed_;
};

}  // namespace nde
