// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <algorithm>
#include <array>
#include <span>

#include "painters.hpp"

namespace nexo {

namespace {

struct Canvas {
  std::vector<unsigned char> &pixels;  // RGB
  int width, height;
  unsigned char *at(int x, int y) {
    return &pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3];
  }
};

void paint(std::span<const Quad> quads, Atlas &atlas, Canvas canvas) {
  const int width = canvas.width, height = canvas.height;
  for (const Quad &quad : quads) {
    const unsigned alpha = quad.colour >> 24;
    const unsigned colour[3] = {quad.colour >> 16 & 0xffU, quad.colour >> 8 & 0xffU, quad.colour & 0xffU};
    const int left = std::max<int>(quad.x, 0), right = std::min(quad.x + quad.w, width);
    const int top = std::max<int>(quad.y, 0), bottom = std::min(quad.y + quad.h, height);
    for (int y = top; y < bottom && left < right; ++y) {
      unsigned char *to = canvas.at(left, y);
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

// Each pixel is the mean of those of the image that it covers.
void paint(const Placed &one, Canvas canvas) {
  const vt::Image &image = *one.image;
  const int left = std::max(static_cast<int>(one.x), 0), top = std::max(static_cast<int>(one.y), 0);
  const int right = std::min(static_cast<int>(one.x + one.width), canvas.width);
  const int bottom = std::min(static_cast<int>(one.y + one.height), canvas.height);
  const double across = one.from_width / one.width, down = one.from_height / one.height;
  const auto place = [](double at, int most) { return std::clamp(static_cast<int>(at), 0, most); };
  for (int y = top; y < bottom; ++y) {
    const int y0 = place(one.from_y + (y - one.y) * down, image.height - 1);
    const int y1 = std::max(place(one.from_y + (y + 1 - one.y) * down, image.height), y0 + 1);
    for (int x = left; x < right; ++x) {
      const int x0 = place(one.from_x + (x - one.x) * across, image.width - 1);
      const int x1 = std::max(place(one.from_x + (x + 1 - one.x) * across, image.width), x0 + 1);
      std::array<unsigned, 4> sum{};
      for (int from_y = y0; from_y < y1; ++from_y)
        for (int from_x = x0; from_x < x1; ++from_x) {
          const std::size_t at = (static_cast<std::size_t>(from_y) * static_cast<std::size_t>(image.width) +
                                  static_cast<std::size_t>(from_x)) * 4;
          for (std::size_t k = 0; k < 4; ++k) sum[k] += image.pixels[at + k];
        }
      const auto count = static_cast<unsigned>((x1 - x0) * (y1 - y0));
      unsigned char *to = canvas.at(x, y);
      for (std::size_t k = 0; k < 3; ++k)
        to[k] = static_cast<unsigned char>(std::min(sum[k] / count + to[k] * (255 - sum[3] / count) / 255, 255U));
    }
  }
}

}  // namespace

void paint_software(const Picture &picture, Font &font, int width, int height, std::vector<unsigned char> &pixels) {
  pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
  const Canvas canvas{pixels, width, height};
  const std::span<const Quad> quads(picture.quads);
  Atlas &atlas = font.atlas();
  if (picture.behind) paint(*picture.behind, canvas);
  else std::ranges::fill(pixels, static_cast<unsigned char>(0));
  paint(quads.first(picture.letters), atlas, canvas);
  for (std::size_t i = 0; i < picture.over; ++i) paint(picture.images[i], canvas);
  paint(quads.subspan(picture.letters, picture.top - picture.letters), atlas, canvas);
  for (std::size_t i = picture.over; i < picture.images.size(); ++i) paint(picture.images[i], canvas);
  paint(quads.subspan(picture.top), atlas, canvas);
}

}  // namespace nexo
