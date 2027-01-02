// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Where the taskbar is: at which edge of the screen, how thick, and how much of
// it has slid out of sight.
#pragma once

#include <string_view>

namespace nde {

enum class Side { Bottom, Top, Left, Right };
enum class Hiding { Off, Smart, Full };  // never, when a window needs the room, always

// Names as in the settings; unknown ones are the first.
Side side_by_name(std::string_view name);
Hiding hiding_by_name(std::string_view name);

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool operator==(const Rect &) const = default;
  bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
  bool overlaps(const Rect &r) const {
    return x < r.x + r.w && r.x < x + w && y < r.y + r.h && r.y < y + h;
  }
};

struct BarPlace {
  static constexpr int kThick = 48, kThin = 36;
  static constexpr int kRoom = 8;   // around a floating one
  static constexpr int kStrip = 2;  // what is left of a hidden one, for the pointer to find

  Side edge = Side::Bottom;
  bool small = false, floating = false;
  int out = 0;  // pixels it has slid out of the screen

  bool operator==(const BarPlace &) const = default;
  bool vertical() const { return edge == Side::Left || edge == Side::Right; }
  int thickness() const { return small ? kThin : kThick; }
  int room() const { return floating ? kRoom : 0; }
  int hidden() const { return thickness() + room() - kStrip; }  // `out` when it is
  bool is_hidden() const { return out >= hidden(); }

  // How far it is from its edge and from the two beside it now, and how much of it is there.
  // It gets thinner instead of leaving the screen: there may be another monitor.
  int gap() const;
  int side_gap() const { return is_hidden() ? 0 : room(); }
  int visible() const;
  // Its contents begin this far before the window, so that they slide with it.
  int shift() const { return edge == Side::Top || edge == Side::Left ? visible() - thickness() : 0; }

  Rect rect(const Rect &screen) const;
  // All that it takes when it is shown, up to the edges.
  Rect whole(const Rect &screen) const;
  // `area` without that.
  Rect rest(const Rect &screen, const Rect &area) const;
  // For something of this size that opens beside a part of the bar.
  Rect beside(const Rect &part, int w, int h, const Rect &screen, const Rect &area) const;
};

}  // namespace nde
