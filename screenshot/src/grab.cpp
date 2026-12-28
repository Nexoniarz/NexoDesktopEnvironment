// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "grab.hpp"

#include <NTK/platform.H>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <algorithm>
#include <bit>
#include <memory>

#include "x11.hpp"

namespace nde {

namespace {

struct FreeImage {
  void operator()(XImage *image) const noexcept { XDestroyImage(image); }
};

// One of the three colours, wherever this kind of screen has it.
class Channel {
 public:
  explicit Channel(unsigned long mask) : mask_(mask), shift_(mask ? std::countr_zero(mask) : 0), most_(mask >> shift_) {}
  unsigned char of(unsigned long pixel) const {
    constexpr unsigned long kFull = 255;
    return static_cast<unsigned char>(most_ ? ((pixel & mask_) >> shift_) * kFull / most_ : 0);
  }

 private:
  unsigned long mask_;
  int shift_;
  unsigned long most_;
};

}  // namespace

std::optional<Shot> grab_screen() {
  const int w = DisplayWidth(n_display, n_screen), h = DisplayHeight(n_display, n_screen);
  const std::unique_ptr<XImage, FreeImage> image(
      XGetImage(n_display, RootWindow(n_display, n_screen), 0, 0, static_cast<unsigned>(w), static_cast<unsigned>(h), AllPlanes, ZPixmap));
  if (!image) return std::nullopt;
  const Visual *visual = DefaultVisual(n_display, n_screen);
  if (visual->red_mask == 0) return std::nullopt;  // with a palette, which nobody has any more
  const Channel red(visual->red_mask), green(visual->green_mask), blue(visual->blue_mask);
  Shot out{w, h, {}};
  out.rgb.reserve(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const unsigned long pixel = XGetPixel(image.get(), x, y);
      for (const Channel &channel : {red, green, blue}) out.rgb.push_back(channel.of(pixel));
    }
  return out;
}

Shot cut(const Shot &shot, const Area &area) {
  const int left = std::clamp(area.x, 0, shot.w), top = std::clamp(area.y, 0, shot.h);
  const int right = std::clamp(area.x + area.w, left, shot.w), bottom = std::clamp(area.y + area.h, top, shot.h);
  Shot out{right - left, bottom - top, {}};
  for (int y = top; y < bottom; ++y) {
    const auto from = shot.rgb.begin() + (static_cast<std::ptrdiff_t>(y) * shot.w + left) * 3;
    out.rgb.insert(out.rgb.end(), from, from + static_cast<std::ptrdiff_t>(out.w) * 3);
  }
  return out;
}

std::optional<Area> active_window() {
  const X11 x;
  if (!x.ok()) return std::nullopt;
  const auto active = x.values(x.root(), x.atom("_NET_ACTIVE_WINDOW"), XCB_ATOM_WINDOW, 1);
  if (active.empty() || active[0] == XCB_WINDOW_NONE) return std::nullopt;
  xcb_window_t window = active[0];
  while (true) {  // up to its frame, which is a child of the root window
    const Reply<xcb_query_tree_reply_t> tree(xcb_query_tree_reply(x.conn(), xcb_query_tree(x.conn(), window), nullptr));
    if (!tree) return std::nullopt;  // it has just been closed
    if (tree->parent == x.root() || tree->parent == XCB_WINDOW_NONE) break;
    window = tree->parent;
  }
  const Reply<xcb_get_geometry_reply_t> place(xcb_get_geometry_reply(x.conn(), xcb_get_geometry(x.conn(), window), nullptr));
  if (!place) return std::nullopt;
  const int border = 2 * place->border_width;
  return Area{place->x, place->y, place->width + border, place->height + border};
}

}  // namespace nde
