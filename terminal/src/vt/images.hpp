// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Pictures that programs show in the terminal: reading them, and where they are.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nexo::vt {

struct Image {
  int width = 0, height = 0;
  std::vector<std::uint8_t> pixels;  // RGBA, premultiplied
};
using ImagePtr = std::shared_ptr<const Image>;

// More than any screen has, and still no way to use up the memory.
constexpr int kLargestSide = 8192;
constexpr std::int64_t kMostPixels = std::int64_t{1} << 24;
bool good_size(std::int64_t width, std::int64_t height);

ImagePtr decode_sixel(std::string_view data);  // what follows the "q"
ImagePtr decode_png(std::string_view data);
// `data`: rows of RGB or RGBA; exactly as long as the size asks for.
ImagePtr image_of(std::string_view data, int width, int height, bool alpha);
std::optional<std::string> inflated(std::string_view data, std::size_t size);  // zlib; to exactly this size
std::string from_base64(std::string_view text);

// A part of an image and where it is seen, in letters from the top left of the view.
struct Shown {
  ImagePtr image;
  double from_x = 0, from_y = 0, from_width = 0, from_height = 0;  // pixels
  double x = 0, y = 0, width = 0, height = 0;                      // letters
  int depth = 0;  // below 0: under the letters
};

// An image cut into pieces of a letter's size. The places of the screen have
// the pieces, so what is written there replaces them.
struct Tiling {
  char32_t first = 0;
  int columns = 0, rows = 0, piece_width = 1, piece_height = 1;
  ImagePtr image;
};

// An image over or under the text, which moves with it.
struct Placement {
  std::uint32_t image_id = 0, id = 0;
  std::int64_t line = 0;  // as in Place; on the alternate screen from its top
  int column = 0;
  int columns = 0, rows = 0;  // the letters that it covers
  Shown shown;                // x and y from that place
};

}  // namespace nexo::vt
