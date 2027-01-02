// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "selection.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace nde {

Selection::Grip Selection::grip_at(int x, int y) const {
  if (area_.empty()) return {};
  const int right = area_.x + area_.w, bottom = area_.y + area_.h;
  if (x < area_.x - kGrip || x > right + kGrip || y < area_.y - kGrip || y > bottom + kGrip) return {};
  const auto near = [](int a, int b) { return std::abs(a - b) <= kGrip; };
  Grip grip{.left = near(x, area_.x), .top = near(y, area_.y), .right = near(x, right), .bottom = near(y, bottom)};
  // In a small one both are near: the nearer one counts.
  if (grip.left && grip.right) (std::abs(x - area_.x) < std::abs(x - right) ? grip.right : grip.left) = false;
  if (grip.top && grip.bottom) (std::abs(y - area_.y) < std::abs(y - bottom) ? grip.bottom : grip.top) = false;
  if (grip.none()) return {true, true, true, true};
  return grip;
}

void Selection::begin(int x, int y) { from_ = From{x, y, area_, grip_at(x, y)}; }

void Selection::drag(int x, int y) {
  if (!from_) return;
  x = std::clamp(x, 0, w_);
  y = std::clamp(y, 0, h_);
  const auto &[from_x, from_y, before, grip] = *from_;
  if (grip.whole()) {
    area_ = before;
    return move(x - from_x, y - from_y);
  }
  int left = grip.none() ? from_x : before.x, top = grip.none() ? from_y : before.y;
  int right = grip.none() ? x : before.x + before.w, bottom = grip.none() ? y : before.y + before.h;
  // As far as the mouse has gone: it seldom has the edge exactly.
  if (grip.left) left = std::clamp(left + x - from_x, 0, w_);
  if (grip.right) right = std::clamp(right + x - from_x, 0, w_);
  if (grip.top) top = std::clamp(top + y - from_y, 0, h_);
  if (grip.bottom) bottom = std::clamp(bottom + y - from_y, 0, h_);
  // Drawn over the opposite edge, they change places.
  area_ = {std::min(left, right), std::min(top, bottom), std::abs(right - left), std::abs(bottom - top)};
}

bool Selection::end() {
  const auto from = std::exchange(from_, std::nullopt);
  if (!from) return false;
  const bool good = area_.w >= kLeast && area_.h >= kLeast && area_ != from->area;
  if (!good) area_ = from->area;
  return good;
}

void Selection::move(int dx, int dy) {
  area_.x = std::clamp(area_.x + dx, 0, std::max(w_ - area_.w, 0));
  area_.y = std::clamp(area_.y + dy, 0, std::max(h_ - area_.h, 0));
}

void Selection::grow(int dx, int dy) {
  area_.w = std::clamp(area_.w + dx, kLeast, std::max(w_ - area_.x, kLeast));
  area_.h = std::clamp(area_.h + dy, kLeast, std::max(h_ - area_.y, kLeast));
}

}  // namespace nde
