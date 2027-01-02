// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "place.hpp"

#include <algorithm>

namespace nde {

Side side_by_name(std::string_view name) {
  if (name == "top") return Side::Top;
  if (name == "left") return Side::Left;
  if (name == "right") return Side::Right;
  return Side::Bottom;
}

Hiding hiding_by_name(std::string_view name) {
  if (name == "smart") return Hiding::Smart;
  if (name == "always") return Hiding::Full;
  return Hiding::Off;
}

int BarPlace::gap() const { return std::max(room() - out, 0); }

int BarPlace::visible() const { return std::max(thickness() - std::max(out - room(), 0), kStrip); }

namespace {

// A band of this thickness along an edge.
Rect band(Side edge, const Rect &s, int gap, int side, int thick) {
  switch (edge) {
    case Side::Top: return {s.x + side, s.y + gap, s.w - 2 * side, thick};
    case Side::Left: return {s.x + gap, s.y + side, thick, s.h - 2 * side};
    case Side::Right: return {s.x + s.w - gap - thick, s.y + side, thick, s.h - 2 * side};
    case Side::Bottom: break;
  }
  return {s.x + side, s.y + s.h - gap - thick, s.w - 2 * side, thick};
}

}  // namespace

Rect BarPlace::rect(const Rect &screen) const { return band(edge, screen, gap(), side_gap(), visible()); }

Rect BarPlace::whole(const Rect &screen) const { return band(edge, screen, 0, 0, thickness() + room()); }

Rect BarPlace::rest(const Rect &screen, const Rect &area) const {
  const Rect bar = whole(screen);
  int left = area.x, top = area.y, right = area.x + area.w, bottom = area.y + area.h;
  switch (edge) {
    case Side::Bottom: bottom = std::min(bottom, bar.y); break;
    case Side::Top: top = std::max(top, bar.y + bar.h); break;
    case Side::Left: left = std::max(left, bar.x + bar.w); break;
    case Side::Right: right = std::min(right, bar.x); break;
  }
  return {left, top, std::max(right - left, 1), std::max(bottom - top, 1)};
}

Rect BarPlace::beside(const Rect &part, int w, int h, const Rect &screen, const Rect &area) const {
  constexpr int kBetween = 8;
  const Rect free = rest(screen, area);
  Rect out_rect{part.x, part.y, w, h};
  switch (edge) {
    case Side::Bottom: out_rect.y = free.y + free.h - kBetween - h; break;
    case Side::Top: out_rect.y = free.y + kBetween; break;
    case Side::Left: out_rect.x = free.x + kBetween; break;
    case Side::Right: out_rect.x = free.x + free.w - kBetween - w; break;
  }
  // Its upper left corner is what has to be seen when it is too large.
  out_rect.x = std::max(std::min(out_rect.x, free.x + free.w - w - kBetween), free.x);
  out_rect.y = std::max(std::min(out_rect.y, free.y + free.h - h - kBetween), free.y);
  return out_rect;
}

}  // namespace nde
