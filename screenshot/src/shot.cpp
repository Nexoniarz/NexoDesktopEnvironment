// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "shot.hpp"

#include <algorithm>
#include <cstddef>

namespace nde {

Area common(const Area &a, const Area &b) {
  const int left = std::max(a.x, b.x), top = std::max(a.y, b.y);
  return {left, top, std::max(std::min(a.x + a.w, b.x + b.w) - left, 0), std::max(std::min(a.y + a.h, b.y + b.h) - top, 0)};
}

Area together(const Area &a, const Area &b) {
  if (a.empty()) return b;
  if (b.empty()) return a;
  const int left = std::min(a.x, b.x), top = std::min(a.y, b.y);
  return {left, top, std::max(a.x + a.w, b.x + b.w) - left, std::max(a.y + a.h, b.y + b.h) - top};
}

Shot cut(const Shot &shot, const Area &area) {
  const int left = std::clamp(area.x, 0, shot.w), top = std::clamp(area.y, 0, shot.h);
  const int right = std::clamp(area.x + area.w, left, shot.w), bottom = std::clamp(area.y + area.h, top, shot.h);
  Shot out{right - left, bottom - top, {}};
  for (int y = top; y < bottom; ++y) {
    const auto from = shot.rgb.begin() + (static_cast<std::ptrdiff_t>(y) * shot.w + left) * 3;
    out.rgb.insert(out.rgb.end(), from, from + static_cast<std::ptrdiff_t>(out.w) * 3);
  }
  return out;
}

}  // namespace nde
