// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "shake.hpp"

namespace nexowm {

namespace {

constexpr std::uint32_t kTogether = 1000;  // milliseconds that all the changes may take
constexpr std::uint32_t kRest = 600;       // without a change until the next shake can begin

}  // namespace

// Times are 32 bits wide and start again from 0 after 49 days: only their
// differences count.
bool Shake::turned(Axis &axis, int at, std::uint32_t time) const {
  if (!axis.known) {
    axis.known = true;
    axis.furthest = at;
    return false;
  }
  const int away = at - axis.furthest;
  if (axis.direction == 0) {
    if (away >= distance_) axis.direction = 1;
    else if (-away >= distance_) axis.direction = -1;
    else return false;
    axis.furthest = at;
    return false;
  }
  if (away * axis.direction >= 0) {
    axis.furthest = at;
    return false;
  }
  if (-away * axis.direction < distance_) return false;  // a hand is never quite still
  axis.direction = -axis.direction;
  axis.furthest = at;
  axis.turns.push_back(time);
  while (time - axis.turns.front() > kTogether) axis.turns.pop_front();
  return true;
}

bool Shake::moved(int x, int y, std::uint32_t time) {
  const bool across = turned(axes_[0], x, time), along = turned(axes_[1], y, time);
  if (!across && !along) return false;
  const bool rested = time - last_turn_ > kRest;
  last_turn_ = time;
  if (resting_ && !rested) return false;
  resting_ = false;
  for (const Axis &axis : axes_) {
    if (static_cast<int>(axis.turns.size()) < turns_) continue;
    for (Axis &done : axes_) done.turns.clear();
    resting_ = true;
    return true;
  }
  return false;
}

}  // namespace nexowm
