// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What changes the pixels of a picture, or of a part of it. Without the toolkit.
#pragma once

#include <array>

#include "shot.hpp"

namespace nde {

// Each from -100 to 100; 0 leaves it as it is.
struct Adjustment {
  int brightness = 0, contrast = 0, saturation = 0, warmth = 0;
  bool operator==(const Adjustment &) const = default;
};
void adjust(Shot &shot, const Area &area, const Adjustment &how);

enum class Effect { Grey, Sepia, Invert, Sharpen, Blur };
constexpr std::array<Effect, 5> kEffects{Effect::Grey, Effect::Sepia, Effect::Invert, Effect::Sharpen, Effect::Blur};
void apply(Shot &shot, const Area &area, Effect effect);

void blur(Shot &shot, const Area &area, int radius);  // what is outside of the area doesn't get into it

// `bytes` for each pixel, such as three colours.
std::vector<unsigned char> resample(const std::vector<unsigned char> &from, int w, int h, int bytes, int new_w, int new_h);
Shot resized(const Shot &shot, int w, int h);
Shot turned(const Shot &shot);                // a quarter to the right
Shot mirrored(const Shot &shot, bool across);  // left and right; else top and bottom

}  // namespace nde
