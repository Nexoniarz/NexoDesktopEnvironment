// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Small pictures of the windows of other programs, made smaller by the X server.
// Only while a compositor runs, and only of windows that are shown.
#pragma once

#include <xcb/render.h>

#include <map>

#include "tasks.hpp"

namespace nde {

class WindowPictures {
 public:
  explicit WindowPictures(const X11 &x);

  // As large as fits into this, in pixels; empty if there is none.
  IconPixels take(xcb_window_t w, int most_width, int most_height) const;

 private:
  xcb_window_t frame_of(xcb_window_t w) const;  // that the window manager has put around it
  IconPixels read(xcb_drawable_t from, int width, int height) const;

  const X11 &x_;
  bool usable_ = false;
  xcb_render_pictformat_t argb_ = 0;
  std::map<xcb_visualid_t, xcb_render_pictformat_t> formats_;
};

}  // namespace nde
