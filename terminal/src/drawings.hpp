// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Characters that are drawn by us and not by a font: lines, blocks, dots and
// arrows have to meet at the edges of their places.
#pragma once

#include <cstdint>
#include <vector>

namespace nexo {

// How much of each pixel is covered, 0 to 255.
struct Mask {
  Mask(int width, int height)
      : w(width), h(height), pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {}
  int w, h;
  std::vector<std::uint8_t> pixels;
};

bool is_drawing(char32_t c);
Mask draw(char32_t c, int width, int height, int line);

// A wave for underlines, as wide as a place, which goes on in the next one.
Mask draw_wave(int width, int height, int line);

}  // namespace nexo
