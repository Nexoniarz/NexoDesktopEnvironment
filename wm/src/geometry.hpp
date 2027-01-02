// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Window geometry: everything here is plain arithmetic without X11, so it can
// be tested without a display.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace nexowm {

// X11 sends positions as int16 and sizes as uint16; servers refuse windows
// larger than 32767 pixels.
inline constexpr int kMaxCoordinate = 32767;
inline constexpr int kMinCoordinate = -32768;

struct Size {
  int w = 0;
  int h = 0;
  bool operator==(const Size &) const = default;
};

struct Rect {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;

  int right() const { return x + w; }    // exclusive
  int bottom() const { return y + h; }   // exclusive
  bool contains(int px, int py) const {
    return px >= x && px < right() && py >= y && py < bottom();
  }
  bool operator==(const Rect &) const = default;
};

// How far a frame reaches beyond its client on each side.
struct Extents {
  int left = 0;
  int right = 0;
  int top = 0;
  int bottom = 0;
  bool operator==(const Extents &) const = default;
};

Rect grow(const Rect &client, const Extents &e);
Rect shrink(const Rect &frame, const Extents &e);

// The area both rectangles cover, 0 when they don't overlap.
std::int64_t overlap_area(const Rect &a, const Rect &b);

// Brings a rectangle into the range the X11 protocol can carry.
Rect clamp_to_protocol(Rect r);

// The part of WM_NORMAL_HINTS that limits a window's size (ICCCM 4.1.2.3).
// All values come from clients: sanitize() makes them safe to calculate with.
struct SizeLimits {
  Size min{1, 1};
  Size max{kMaxCoordinate, kMaxCoordinate};
  Size base{0, 0};
  Size increment{1, 1};
  // Aspect ratios as fractions; a zero denominator means "no limit".
  Size min_aspect{0, 0};
  Size max_aspect{0, 0};

  bool fixed_size() const { return min == max; }
};

SizeLimits sanitize(SizeLimits limits);
Size constrain(Size wanted, const SizeLimits &limits);

// Halves and quarters of the work area that windows can be tiled to.
enum class Tile { None, Left, Right, TopLeft, TopRight, BottomLeft, BottomRight };

Rect tile_rect(Tile tile, const Rect &workarea);

// What happens when a dragged window is dropped with the pointer at an edge.
struct DropZone {
  Tile tile = Tile::None;
  bool maximize = false;
  bool operator==(const DropZone &) const = default;
};

DropZone drop_zone(int px, int py, const Rect &monitor, int edge);

// Moves a rectangle so that edges closer than `distance` to an edge of the
// work area or of another window touch it.
Rect snap_move(Rect r, const Rect &workarea, const std::vector<Rect> &others, int distance);

// Space a panel reserves at the edges of the whole screen
// (_NET_WM_STRUT_PARTIAL): thickness, and the inclusive range along the edge.
struct Strut {
  int left = 0, right = 0, top = 0, bottom = 0;
  int left_start = 0, left_end = kMaxCoordinate;
  int right_start = 0, right_end = kMaxCoordinate;
  int top_start = 0, top_end = kMaxCoordinate;
  int bottom_start = 0, bottom_end = kMaxCoordinate;
  bool operator==(const Strut &) const = default;
};

// The part of a monitor that no panel has reserved.
Rect workarea(const Rect &monitor, const Size &screen, const std::vector<Strut> &struts);

// Index of the monitor a rectangle is mostly on; the nearest one when it is
// on none. `monitors` must not be empty.
std::size_t monitor_for(const Rect &r, const std::vector<Rect> &monitors);

// Where to put a new window: the free spot that covers the least of the other
// windows, or the middle of the work area when there is nothing to avoid.
Rect place(Size size, const Rect &workarea, const std::vector<Rect> &others);

// Moves (and only if needed shrinks) a rectangle so it lies inside `area`.
Rect fit_inside(Rect r, const Rect &area);

}  // namespace nexowm
