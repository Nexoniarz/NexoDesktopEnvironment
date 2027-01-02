// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The rectangle over the part of the screen that is wanted, and how the mouse and the
// arrow keys change it. Without the toolkit.
#pragma once

#include <optional>

#include "shot.hpp"

namespace nde {

class Selection {
 public:
  static constexpr int kLeast = 3;  // smaller is a click that has slipped
  static constexpr int kGrip = 10;  // this near to an edge the mouse has it

  // What the mouse has in its hand: edges, all four for the whole of it, or none for a new one.
  struct Grip {
    bool left = false, top = false, right = false, bottom = false;
    bool none() const { return !left && !top && !right && !bottom; }
    bool whole() const { return left && top && right && bottom; }
    bool operator==(const Grip &) const = default;
  };

  Selection(int w, int h) : w_(w), h_(h) {}  // of the screen

  const Area &area() const { return area_; }
  void set(const Area &area) { area_ = common(area, {0, 0, w_, h_}); }
  void clear() { area_ = {}; }

  Grip grip_at(int x, int y) const;
  void begin(int x, int y);    // the button goes down there
  void drag(int x, int y);
  bool end();                  // false: it was only a click, and the area is as it was before
  bool dragging() const { return from_.has_value(); }

  void move(int dx, int dy);   // not out of the screen
  void grow(int dx, int dy);   // its right and lower edge

 private:
  struct From {
    int x, y;
    Area area;
    Grip grip;
  };
  int w_, h_;
  Area area_;
  std::optional<From> from_;
};

}  // namespace nde
