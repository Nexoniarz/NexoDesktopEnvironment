// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <xcb/sync.h>
#include <xcb/xcb.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "decoration.hpp"
#include "geometry.hpp"

namespace nexowm {

inline constexpr std::uint32_t kAllWorkspaces = 0xFFFFFFFF;  // EWMH's value

// Values of WM_STATE (ICCCM 4.1.3.1).
inline constexpr std::uint32_t kWithdrawnState = 0;
inline constexpr std::uint32_t kNormalState = 1;
inline constexpr std::uint32_t kIconicState = 3;

enum class WindowType { Normal, Dialog, Utility, Splash, Dock, Desktop, Notification };

// A window we manage, with the frame around it.
//
// `floating` is the truth about where the window goes when it is neither
// tiled, maximized nor fullscreen; the geometry on screen is always worked out
// from it and those states, so leaving a state needs no saved copy.
struct Client {
  xcb_window_t window = XCB_WINDOW_NONE;
  xcb_window_t frame = XCB_WINDOW_NONE;
  xcb_window_t handle = XCB_WINDOW_NONE;  // input-only, just below the frame: grabs its edges

  // Its edge in the lower corners, over the program's window; only without a compositor.
  std::array<xcb_window_t, 2> corner_lines{XCB_WINDOW_NONE, XCB_WINDOW_NONE};

  Rect floating;      // the client area, in root coordinates
  Rect frame_rect;    // as last sent to the server
  Rect client_rect;   // likewise, in root coordinates
  Extents extents;    // likewise
  bool laid_out = false;

  WindowType type = WindowType::Normal;
  std::string title;
  std::string sandbox;
  Icon icon;
  xcb_window_t transient_for = XCB_WINDOW_NONE;
  SizeLimits limits;
  int gravity = 1;  // NorthWest
  xcb_visualid_t visual = 0;  // the frame's
  Extents csd;  // invisible shadow of windows that decorate themselves
  std::optional<Strut> strut;
  std::uint32_t workspace = 0;
  std::uint16_t original_border = 0;

  bool wants_decoration = true;
  bool accepts_input = true;
  bool takes_focus = false;  // WM_TAKE_FOCUS
  bool can_delete = false;   // WM_DELETE_WINDOW
  bool answers_ping = false;       // _NET_WM_PING
  bool announces_drawing = false;  // _NET_WM_SYNC_REQUEST

  // See patience.cpp.
  using Deadline = std::optional<std::chrono::steady_clock::time_point>;
  Deadline answer_by;  // asked whether it lives
  bool hangs = false;  // no answer: closing it again ends it
  Deadline draw_by;    // has a new size to draw
  bool draws_late = false;
  xcb_sync_counter_t sync_counter = XCB_NONE;
  xcb_sync_alarm_t sync_alarm = XCB_NONE;
  std::int64_t sync_value = 0;

  bool shaped = false;
  bool frame_shaped = false;
  bool frame_lets_through = false;  // clicks, where the program does
  std::vector<std::uint32_t> own_look;  // _NEXO_LOOK of a panel: it knows best
  std::vector<std::uint32_t> look;      // likewise of the frame, as last sent

  bool mapped = false;
  bool minimized = false;
  bool fullscreen = false;
  bool max_horz = false;
  bool max_vert = false;
  bool above = false;
  bool in_front = false;  // a panel that is over a window in full screen, by its _NEXO_IN_FRONT
  bool below = false;
  bool modal = false;
  bool skip_taskbar = false;
  bool skip_pager = false;
  bool urgent = false;
  Tile tile = Tile::None;

  Button hover = Button::None;
  Button pressed = Button::None;
  unsigned cursor_edges = 0;  // the resize cursor shown now
  xcb_window_t cursor_on = XCB_WINDOW_NONE;  // the frame or the handle, which has it
  bool needs_redraw = true;

  bool is_floating() const {
    return !fullscreen && !max_horz && !max_vert && tile == Tile::None;
  }
  bool maximized() const { return max_horz && max_vert; }
  bool decorated() const { return wants_decoration && !fullscreen; }
  bool resizable() const { return !limits.fixed_size(); }
  // Panels and the desktop are part of the furniture: never focused by
  // switching, never moved.
  bool is_furniture() const { return type == WindowType::Dock || type == WindowType::Desktop; }
};

}  // namespace nexowm
