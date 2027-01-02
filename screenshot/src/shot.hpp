// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Pictures in memory. Without the toolkit.
#pragma once

#include <vector>

namespace nde {

struct Area {
  int x = 0, y = 0, w = 0, h = 0;
  bool empty() const { return w <= 0 || h <= 0; }
  bool operator==(const Area &) const = default;
};

Area common(const Area &a, const Area &b);    // what lies in both
Area together(const Area &a, const Area &b);  // the smallest one around both

struct Shot {
  int w = 0, h = 0;
  std::vector<unsigned char> rgb;
  Area area() const { return {0, 0, w, h}; }
};

Shot cut(const Shot &shot, const Area &area);  // only what lies inside of the shot

}  // namespace nde
