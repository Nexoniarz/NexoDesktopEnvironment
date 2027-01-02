// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "grab.hpp"

#include <NTK/platform.H>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <xcb/xtest.h>

#include <bit>
#include <chrono>
#include <cstdint>
#include <memory>
#include <ranges>
#include <span>
#include <thread>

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

namespace {

enum class Pointer { Free, Held, Taken };  // Held: the user has a button down

Pointer pointer_now() {
  const Window root = RootWindow(n_display, n_screen);
  Window any_root = None, child = None;
  int x = 0, y = 0, inside_x = 0, inside_y = 0;
  unsigned mask = 0;
  XQueryPointer(n_display, root, &any_root, &child, &x, &y, &inside_x, &inside_y, &mask);
  if (mask & (Button1Mask | Button2Mask | Button3Mask)) return Pointer::Held;
  if (XGrabPointer(n_display, root, False, 0, GrabModeAsync, GrabModeAsync, None, None, CurrentTime) == AlreadyGrabbed)
    return Pointer::Taken;
  XUngrabPointer(n_display, CurrentTime);
  return Pointer::Free;
}

}  // namespace

void close_menus() {
  constexpr int kTries = 12;  // a menu in a menu in a menu, and the keys that started us are still down at first
  constexpr auto kPause = std::chrono::milliseconds(60);
  const std::unique_ptr<xcb_connection_t, decltype(&xcb_disconnect)> x(xcb_connect(nullptr, nullptr), xcb_disconnect);
  const xcb_query_extension_reply_t *const test = xcb_connection_has_error(x.get()) ? nullptr : xcb_get_extension_data(x.get(), &xcb_test_id);
  const KeyCode escape = XKeysymToKeycode(n_display, XK_Escape);
  if (!test || !test->present || escape == 0) return;
  for (int i = 0; i < kTries; ++i) {
    const Pointer now = pointer_now();
    if (now == Pointer::Free) return;
    if (now == Pointer::Taken) {
      for (const std::uint8_t kind : {XCB_KEY_PRESS, XCB_KEY_RELEASE}) xcb_test_fake_input(x.get(), kind, escape, XCB_CURRENT_TIME, XCB_NONE, 0, 0, 0);
      xcb_flush(x.get());
    }
    std::this_thread::sleep_for(kPause);
  }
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

std::vector<Area> windows_on_screen() {
  std::vector<Area> out;
  const X11 x;
  if (!x.ok()) return out;
  const Reply<xcb_query_tree_reply_t> tree(xcb_query_tree_reply(x.conn(), xcb_query_tree(x.conn(), x.root()), nullptr));
  if (!tree) return out;
  const std::span<const xcb_window_t> all(xcb_query_tree_children(tree.get()), static_cast<std::size_t>(xcb_query_tree_children_length(tree.get())));
  const int wide = DisplayWidth(n_display, n_screen), high = DisplayHeight(n_display, n_screen);
  constexpr int kLeast = 16;  // smaller ones are helpers that nobody sees
  for (const xcb_window_t window : std::views::reverse(all)) {
    const auto asked = xcb_get_window_attributes(x.conn(), window);
    const Reply<xcb_get_geometry_reply_t> place(xcb_get_geometry_reply(x.conn(), xcb_get_geometry(x.conn(), window), nullptr));
    const Reply<xcb_get_window_attributes_reply_t> about(xcb_get_window_attributes_reply(x.conn(), asked, nullptr));
    if (!place || !about || about->map_state != XCB_MAP_STATE_VIEWABLE || about->_class != XCB_WINDOW_CLASS_INPUT_OUTPUT) continue;
    const int border = 2 * place->border_width;
    const Area seen = common({place->x, place->y, place->width + border, place->height + border}, {0, 0, wide, high});
    if (seen.w >= kLeast && seen.h >= kLeast) out.push_back(seen);
  }
  return out;
}

}  // namespace nde
