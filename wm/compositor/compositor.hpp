// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Puts the windows of the screen together: those with an alpha channel over
// what is behind them, with round corners and shadows where the window manager
// asks for them (_NEXO_LOOK), shown at once and in step with the monitor.
//
// A program of its own, so that a mistake in here can't take the window
// manager along. RENDER does the drawing, which is the graphics card's work
// with every current driver.
#pragma once

#include <xcb/damage.h>
#include <xcb/render.h>
#include <xcb/xcb.h>

#include <chrono>
#include <cstdint>
#include <list>
#include <map>
#include <utility>
#include <vector>

#include "geometry.hpp"
#include "x11.hpp"

namespace nexowm {

class Compositor {
 public:
  // Throws std::runtime_error when the server can't do it, or another
  // compositor runs.
  explicit Compositor(X11 &x);

  // Until another compositor takes over. False when the connection was lost.
  bool run();

 private:
  struct Window {
    xcb_window_t id = XCB_WINDOW_NONE;
    Rect rect;  // with its border
    bool mapped = false, alpha = false, damaged = false;
    bool direct = false;  // shown by the server itself, for full speed
    xcb_visualid_t visual = 0;
    std::uint8_t depth = 0;
    int radius = 0, shadow = 0;
    std::uint32_t line = 0;  // the colour of its edge, which the program inside covers in the corners
    int line_width = 0;
    std::uint32_t opacity = 0xffffffffU;
    bool shaped = false;
    std::vector<Rect> shape;  // in the window's coordinates
    xcb_damage_damage_t damage = XCB_NONE;
    xcb_pixmap_t pixmap = XCB_NONE;
    xcb_render_picture_t picture = XCB_NONE, mask = XCB_NONE;

    // Others, input-only ones, are here for their place in the order.
    bool has_contents() const { return damage != XCB_NONE; }
    bool solid() const { return !alpha && opacity == 0xffffffffU && !shaped; }
  };
  using Windows = std::list<Window>;  // bottom to top

  struct Shadow {
    int reach = 0;
    xcb_render_picture_t corners = XCB_NONE;  // all four, side by side
    xcb_render_picture_t top = XCB_NONE, bottom = XCB_NONE, left = XCB_NONE, right = XCB_NONE;
  };

  void check_extensions();
  void acquire_selection();
  void find_formats();
  void take_screen();
  void make_buffer();
  void read_monitors();

  void add(xcb_window_t id);
  void remove(Windows::iterator w);
  Windows::iterator find(xcb_window_t id);
  void put_above(Windows::iterator w, xcb_window_t sibling);
  void read_look(Window &w);
  void read_opacity(Window &w);
  void read_shape(Window &w);
  void map(Window &w);
  void unmap(Window &w);
  void drop_picture(Window &w);
  void drop_mask(Window &w);
  bool ready(Window &w);  // has a picture of its contents

  void handle(const xcb_generic_event_t &event);
  void on_configure(const xcb_configure_notify_event_t &e);
  void on_property(const xcb_property_notify_event_t &e);
  void on_present(const xcb_ge_generic_event_t &e);

  static Rect extents(const Window &w);  // with its shadow
  static std::vector<Rect> outside(const Window &w);
  void spoil(const Rect &r);             // has to be drawn again
  void choose_direct();
  void show_directly(Window *w);
  void paint();
  void paint_shadow(const Window &w);
  void paint_window(Window &w);
  void paint_line(const Window &w);
  // Four corners as pictures of transparency, side by side: 2 * radius each way.
  std::vector<std::uint8_t> four_corners(const std::vector<std::uint8_t> &corner, int radius);
  void clip(const std::vector<Rect> &rects);
  void present();
  void make_mask(Window &w);
  const Shadow &shadow(int level);
  xcb_render_picture_t make_alpha(int width, int height, const std::vector<std::uint8_t> &values,
                                  bool repeat);
  void put_alpha(xcb_pixmap_t pixmap, int x, int y, int width, int height,
                 const std::vector<std::uint8_t> &values);

  X11 &x_;
  xcb_window_t owner_ = XCB_WINDOW_NONE, overlay_ = XCB_WINDOW_NONE;
  std::uint8_t damage_event_ = 0, shape_event_ = 0, randr_event_ = 0, present_opcode_ = 0;
  std::map<xcb_visualid_t, xcb_render_directformat_t> direct_formats_;
  std::map<xcb_visualid_t, xcb_render_pictformat_t> formats_;
  xcb_render_pictformat_t alpha_format_ = 0;

  Size screen_;
  std::vector<Rect> monitors_;
  xcb_pixmap_t buffer_ = XCB_NONE;
  std::map<std::pair<int, int>, xcb_render_picture_t> lines_;  // by radius and width
  xcb_render_picture_t canvas_ = XCB_NONE, black_ = XCB_NONE;
  std::map<int, Shadow> shadows_;

  Windows windows_;
  std::vector<Rect> spoilt_;
  xcb_window_t direct_ = XCB_WINDOW_NONE;
  bool check_direct_ = true;

  std::uint32_t serial_ = 0;
  bool idle_ = true, shown_ = true;  // the buffer is ours again; it was on the screen
  std::chrono::steady_clock::time_point sent_{};
  bool running_ = true;
};

}  // namespace nexowm
