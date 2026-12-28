// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What is on the screen now, in pixels.
#pragma once

#include <optional>
#include <vector>

namespace nde {

struct Area {
  int x = 0, y = 0, w = 0, h = 0;
};

struct Shot {
  int w = 0, h = 0;
  std::vector<unsigned char> rgb;
};

std::optional<Shot> grab_screen();
Shot cut(const Shot &shot, const Area &area);  // only what lies inside of the shot
// The active window with its frame; nullopt if there is none.
std::optional<Area> active_window();

}  // namespace nde
