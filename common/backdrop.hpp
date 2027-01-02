// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What is behind the tiles: a colour and a pattern the user has chosen.
#pragma once

#include <NTK/platform_types.h>

#include "colours.hpp"

namespace nde {

// The colour of the ground, as the toolkit's colour.
unsigned ground_colour(Hue hue);

// The pattern on the ground, in this rectangle of what is drawn on now.
void draw_pattern(Pattern pattern, Hue hue, int x, int y, int w, int h);

// Keeps the drawn pattern, so parts of it can be put back quickly.
class Backdrop {
 public:
  Backdrop() = default;
  ~Backdrop();
  Backdrop(const Backdrop &) = delete;
  Backdrop &operator=(const Backdrop &) = delete;

  // It is a little wider than the window: it moves when the tiles do, but less.
  static constexpr int kSpare = 200;

  void prepare(Pattern pattern, Hue hue, int w, int h);  // draws only what is new
  void shift(int pixels) { shift_ = pixels; }
  void draw(int x, int y, int w, int h) const;  // in the window's coordinates

 private:
  void drop();

  N_Offscreen picture_{};
  Pattern pattern_ = Pattern::Plain;
  Hue hue_ = Hue::Plain;
  unsigned ground_ = 0;
  int w_ = 0, h_ = 0, shift_ = 0;
};

}  // namespace nde
