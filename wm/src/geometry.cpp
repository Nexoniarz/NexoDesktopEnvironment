// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "geometry.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace nexowm {

namespace {

// A panel may not take more of a monitor than leaves this much for windows;
// a larger reservation is a mistake of the panel and is ignored.
constexpr int kMinWorkarea = 100;

// Corner quarters of a side edge: the outer 1/4 at each end gives a quarter
// tile, the rest gives half the screen.
constexpr int kCornerFraction = 4;

bool ranges_overlap(int a1, int a2, int b1, int b2) { return a1 < b2 && b1 < a2; }

}  // namespace

Rect grow(const Rect &c, const Extents &e) {
  return {c.x - e.left, c.y - e.top, c.w + e.left + e.right, c.h + e.top + e.bottom};
}

Rect shrink(const Rect &f, const Extents &e) {
  return {f.x + e.left, f.y + e.top, std::max(1, f.w - e.left - e.right),
          std::max(1, f.h - e.top - e.bottom)};
}

std::int64_t overlap_area(const Rect &a, const Rect &b) {
  const std::int64_t w = std::min(a.right(), b.right()) - std::max(a.x, b.x);
  const std::int64_t h = std::min(a.bottom(), b.bottom()) - std::max(a.y, b.y);
  return w > 0 && h > 0 ? w * h : 0;
}

Rect clamp_to_protocol(Rect r) {
  r.x = std::clamp(r.x, kMinCoordinate, kMaxCoordinate);
  r.y = std::clamp(r.y, kMinCoordinate, kMaxCoordinate);
  r.w = std::clamp(r.w, 1, kMaxCoordinate);
  r.h = std::clamp(r.h, 1, kMaxCoordinate);
  return r;
}

SizeLimits sanitize(SizeLimits l) {
  l.min.w = std::clamp(l.min.w, 1, kMaxCoordinate);
  l.min.h = std::clamp(l.min.h, 1, kMaxCoordinate);
  // Some clients send a maximum of 0 to say "none".
  l.max.w = l.max.w <= 0 ? kMaxCoordinate : std::min(l.max.w, kMaxCoordinate);
  l.max.h = l.max.h <= 0 ? kMaxCoordinate : std::min(l.max.h, kMaxCoordinate);
  l.max.w = std::max(l.max.w, l.min.w);
  l.max.h = std::max(l.max.h, l.min.h);
  l.base.w = std::clamp(l.base.w, 0, kMaxCoordinate);
  l.base.h = std::clamp(l.base.h, 0, kMaxCoordinate);
  l.increment.w = std::clamp(l.increment.w, 1, kMaxCoordinate);
  l.increment.h = std::clamp(l.increment.h, 1, kMaxCoordinate);
  if (l.min_aspect.w <= 0 || l.min_aspect.h <= 0) l.min_aspect = {0, 0};
  if (l.max_aspect.w <= 0 || l.max_aspect.h <= 0) l.max_aspect = {0, 0};
  return l;
}

Size constrain(Size s, const SizeLimits &l) {
  s.w = std::clamp(s.w, l.min.w, l.max.w);
  s.h = std::clamp(s.h, l.min.h, l.max.h);

  // 64 bits: clients choose the fractions, up to 2^31 each.
  if (l.max_aspect.h > 0) {
    const std::int64_t widest = std::int64_t{s.h} * l.max_aspect.w / l.max_aspect.h;
    if (s.w > widest) s.w = static_cast<int>(widest);
  }
  if (l.min_aspect.h > 0) {
    const std::int64_t tallest = std::int64_t{s.w} * l.min_aspect.h / l.min_aspect.w;
    if (s.h > tallest) s.h = static_cast<int>(tallest);
  }

  if (s.w > l.base.w) s.w -= (s.w - l.base.w) % l.increment.w;
  if (s.h > l.base.h) s.h -= (s.h - l.base.h) % l.increment.h;
  return {std::max(s.w, l.min.w), std::max(s.h, l.min.h)};
}

Rect tile_rect(Tile tile, const Rect &a) {
  // The right and bottom parts take the odd pixel, so tiles always meet.
  const int lw = a.w / 2, rw = a.w - lw, th = a.h / 2, bh = a.h - th;
  switch (tile) {
    case Tile::Left: return {a.x, a.y, lw, a.h};
    case Tile::Right: return {a.x + lw, a.y, rw, a.h};
    case Tile::TopLeft: return {a.x, a.y, lw, th};
    case Tile::TopRight: return {a.x + lw, a.y, rw, th};
    case Tile::BottomLeft: return {a.x, a.y + th, lw, bh};
    case Tile::BottomRight: return {a.x + lw, a.y + th, rw, bh};
    case Tile::None: break;
  }
  return a;
}

DropZone drop_zone(int px, int py, const Rect &m, int edge) {
  const bool left = px < m.x + edge;
  const bool right = px >= m.right() - edge;
  if (left || right) {
    const int corner = m.h / kCornerFraction;
    if (py < m.y + corner) return {left ? Tile::TopLeft : Tile::TopRight, false};
    if (py >= m.bottom() - corner) return {left ? Tile::BottomLeft : Tile::BottomRight, false};
    return {left ? Tile::Left : Tile::Right, false};
  }
  if (py < m.y + edge) return {Tile::None, true};
  return {};
}

Rect snap_move(Rect r, const Rect &wa, const std::vector<Rect> &others, int distance) {
  int best_x = distance + 1, best_y = distance + 1;
  const auto offer = [](int &best, int delta) {
    if (std::abs(delta) < std::abs(best)) best = delta;
  };

  offer(best_x, wa.x - r.x);
  offer(best_x, wa.right() - r.right());
  offer(best_y, wa.y - r.y);
  offer(best_y, wa.bottom() - r.bottom());
  for (const Rect &o : others) {
    if (ranges_overlap(r.y, r.bottom(), o.y, o.bottom())) {
      offer(best_x, o.right() - r.x);
      offer(best_x, o.x - r.right());
    }
    if (ranges_overlap(r.x, r.right(), o.x, o.right())) {
      offer(best_y, o.bottom() - r.y);
      offer(best_y, o.y - r.bottom());
    }
  }
  if (std::abs(best_x) <= distance) r.x += best_x;
  if (std::abs(best_y) <= distance) r.y += best_y;
  return r;
}

Rect workarea(const Rect &m, const Size &screen, const std::vector<Strut> &struts) {
  int left = m.x, right = m.right(), top = m.y, bottom = m.bottom();
  for (const Strut &s : struts) {
    // The ranges are inclusive in the protocol. A strut that would swallow the
    // monitor belongs to another one: struts count from the screen's edge.
    if (s.left > 0 && ranges_overlap(m.y, m.bottom(), s.left_start, s.left_end + 1) &&
        s.left <= m.right() - kMinWorkarea)
      left = std::max(left, s.left);
    if (s.right > 0 && ranges_overlap(m.y, m.bottom(), s.right_start, s.right_end + 1) &&
        screen.w - s.right >= m.x + kMinWorkarea)
      right = std::min(right, screen.w - s.right);
    if (s.top > 0 && ranges_overlap(m.x, m.right(), s.top_start, s.top_end + 1) &&
        s.top <= m.bottom() - kMinWorkarea)
      top = std::max(top, s.top);
    if (s.bottom > 0 && ranges_overlap(m.x, m.right(), s.bottom_start, s.bottom_end + 1) &&
        screen.h - s.bottom >= m.y + kMinWorkarea)
      bottom = std::min(bottom, screen.h - s.bottom);
  }
  if (right - left < kMinWorkarea || bottom - top < kMinWorkarea) return m;
  return {left, top, right - left, bottom - top};
}

std::size_t monitor_for(const Rect &r, const std::vector<Rect> &monitors) {
  std::size_t best = 0;
  std::int64_t best_area = 0;
  for (std::size_t i = 0; i < monitors.size(); ++i) {
    const std::int64_t area = overlap_area(r, monitors[i]);
    if (area > best_area) {
      best_area = area;
      best = i;
    }
  }
  if (best_area > 0) return best;

  std::int64_t best_distance = std::numeric_limits<std::int64_t>::max();
  const std::int64_t cx = std::int64_t{r.x} + r.w / 2, cy = std::int64_t{r.y} + r.h / 2;
  for (std::size_t i = 0; i < monitors.size(); ++i) {
    const Rect &m = monitors[i];
    const std::int64_t dx = std::max<std::int64_t>({m.x - cx, 0, cx - m.right()});
    const std::int64_t dy = std::max<std::int64_t>({m.y - cy, 0, cy - m.bottom()});
    if (dx * dx + dy * dy < best_distance) {
      best_distance = dx * dx + dy * dy;
      best = i;
    }
  }
  return best;
}

Rect place(Size size, const Rect &wa, const std::vector<Rect> &others) {
  const Rect centred = fit_inside(
      {wa.x + (wa.w - size.w) / 2, wa.y + (wa.h - size.h) / 2, size.w, size.h}, wa);

  // The best spot always touches an edge of a window or of the work area, so
  // only those positions need to be tried.
  std::vector<int> xs{centred.x, wa.x, wa.right() - size.w};
  std::vector<int> ys{centred.y, wa.y, wa.bottom() - size.h};
  // Trying all pairs is cubic in the number of windows; beyond this many the
  // rest hardly changes the answer.
  constexpr std::size_t kMaxConsidered = 24;
  const std::size_t n = std::min(others.size(), kMaxConsidered);
  for (std::size_t i = 0; i < n; ++i) {
    xs.push_back(others[i].right());
    xs.push_back(others[i].x - size.w);
    ys.push_back(others[i].bottom());
    ys.push_back(others[i].y - size.h);
  }

  Rect best = centred;
  std::int64_t best_cover = std::numeric_limits<std::int64_t>::max();
  for (const int y : ys) {
    for (const int x : xs) {
      const Rect candidate{x, y, size.w, size.h};
      if (fit_inside(candidate, wa) != candidate) continue;
      std::int64_t cover = 0;
      for (std::size_t i = 0; i < n; ++i) cover += overlap_area(candidate, others[i]);
      if (cover < best_cover) {
        best_cover = cover;
        best = candidate;
      }
    }
  }
  return best;
}

Rect fit_inside(Rect r, const Rect &a) {
  r.w = std::min(r.w, a.w);
  r.h = std::min(r.h, a.h);
  r.x = std::clamp(r.x, a.x, a.right() - r.w);
  r.y = std::clamp(r.y, a.y, a.bottom() - r.h);
  return r;
}

}  // namespace nexowm
