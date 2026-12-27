// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <algorithm>

#include "painters.hpp"

namespace nexo {

void paint_software(const std::vector<Quad> &quads, Font &font, int width, int height,
                    std::vector<unsigned char> &pixels) {
  Atlas &atlas = font.atlas();
  pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
  for (const Quad &quad : quads) {
    const unsigned alpha = quad.colour >> 24;
    const unsigned colour[3] = {quad.colour >> 16 & 0xffU, quad.colour >> 8 & 0xffU, quad.colour & 0xffU};
    const int left = std::max<int>(quad.x, 0), right = std::min(quad.x + quad.w, width);
    const int top = std::max<int>(quad.y, 0), bottom = std::min(quad.y + quad.h, height);
    for (int y = top; y < bottom && left < right; ++y) {
      unsigned char *to = &pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(left)) * 3];
      const std::uint8_t *from =
          quad.kind == Quad::Plain ? nullptr : atlas.at(quad.from_x + left - quad.x, quad.from_y + y - quad.y);
      for (int x = left; x < right; ++x, to += 3) {
        const unsigned cover = from ? from[3] : alpha;
        for (int k = 0; k < 3; ++k) {
          const unsigned own = quad.kind == Quad::Image ? from[k] * 255U : colour[k] * cover;
          to[k] = static_cast<unsigned char>((own + to[k] * (255 - cover) + 127) / 255);
        }
        if (from) from += 4;
      }
    }
  }
}

}  // namespace nexo
