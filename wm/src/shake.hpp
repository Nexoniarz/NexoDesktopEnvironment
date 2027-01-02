// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Shaking: a window that is moved quickly there and back a few times.
#pragma once

#include <array>
#include <cstdint>
#include <deque>

namespace nexowm {

class Shake {
 public:
  // `turns`: how often the direction has to change; `distance`: how far the
  // pointer has to come between two changes, in pixels.
  Shake(int turns, int distance) : turns_(turns), distance_(distance) {}

  // The pointer came here (the time is the X server's, in milliseconds).
  // True when that makes it a shake; then it has to rest before the next one.
  bool moved(int x, int y, std::uint32_t time);

 private:
  struct Axis {
    bool known = false;
    int furthest = 0;   // where it was last before it turns
    int direction = 0;  // -1, 1; 0: not yet known
    std::deque<std::uint32_t> turns;
  };
  bool turned(Axis &axis, int at, std::uint32_t time) const;

  int turns_, distance_;
  std::array<Axis, 2> axes_;
  bool resting_ = false;
  std::uint32_t last_turn_ = 0;
};

}  // namespace nexowm
