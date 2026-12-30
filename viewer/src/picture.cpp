// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "picture.hpp"

#include <NTK/N_BMP_Image.H>
#include <NTK/N_GIF_Image.H>
#include <NTK/N_JPEG_Image.H>
#include <NTK/N_PNG_Image.H>
#include <NTK/N_SVG_Image.H>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <system_error>
#include <utility>

#include "pictures.hpp"

namespace nexo {

namespace {

constexpr int kLongestSide = 30000;     // X can't have larger ones
constexpr int kSmallest = 256;          // no smaller sizes are made of one like this
constexpr int kDrawingSide = 2048;      // of an SVG, which has no size of its own
constexpr std::size_t kStart = 128 * 1024;  // EXIF is within the first 64 KiB, after a few small things

std::vector<unsigned char> start_of(const std::filesystem::path &file) {
  std::error_code error;
  if (!std::filesystem::is_regular_file(file, error)) return {};  // a pipe would never end
  std::vector<unsigned char> bytes(kStart);
  std::ifstream in(file, std::ios::binary);
  in.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));  // char may alias everything
  bytes.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  return bytes;
}

std::unique_ptr<N_RGB_Image> decode(const std::filesystem::path &file, Format format) {
  switch (format) {
    case Format::Png: return std::make_unique<N_PNG_Image>(file.c_str());
    case Format::Jpeg: return std::make_unique<N_JPEG_Image>(file.c_str());
    case Format::Bmp: return std::make_unique<N_BMP_Image>(file.c_str());
    case Format::Gif: {
      const N_GIF_Image gif(file.c_str());
      if (gif.fail() || gif.w() <= 0 || gif.h() <= 0) return nullptr;
      return std::make_unique<N_RGB_Image>(&gif);
    }
    case Format::Svg: {
      auto drawing = std::make_unique<N_SVG_Image>(file.c_str());
      if (drawing->fail() || drawing->w() <= 0 || drawing->h() <= 0) return nullptr;
      drawing->resize(kDrawingSide, kDrawingSide);  // keeps its proportions
      return drawing;
    }
    case Format::None: break;
  }
  return nullptr;
}

std::unique_ptr<N_RGB_Image> turned_copy(const N_RGB_Image &from, Turn turn) {
  const int w = from.data_w(), h = from.data_h(), depth = from.d();
  const auto row = static_cast<std::size_t>(from.ld() ? from.ld() : w * depth), step = static_cast<std::size_t>(depth);
  const bool lies = turn.quarters % 2 != 0;
  const int to_w = lies ? h : w, to_h = lies ? w : h;
  auto points = std::make_unique<uchar[]>(static_cast<std::size_t>(to_w) * static_cast<std::size_t>(to_h) * step);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const Point p = turned({x, y}, w, h, turn);
      const std::size_t to = (static_cast<std::size_t>(p.y) * static_cast<std::size_t>(to_w) + static_cast<std::size_t>(p.x)) * step;
      std::memcpy(&points[to], from.array + static_cast<std::size_t>(y) * row + static_cast<std::size_t>(x) * step, step);
    }
  auto copy = std::make_unique<N_RGB_Image>(points.get(), to_w, to_h, depth);
  points.release();       // it is the picture's now
  copy->alloc_array = 1;  // which deletes it
  return copy;
}

}  // namespace

std::shared_ptr<Picture> Picture::read(const std::filesystem::path &file, int quarters) {
  const std::vector<unsigned char> start = start_of(file);
  const Format format = format_of(start, file);
  auto whole = start.empty() ? nullptr : decode(file, format);
  if (!whole || whole->fail() || !whole->array || whole->data_w() <= 0 || whole->data_h() <= 0 || whole->d() < 1 ||
      std::max(whole->data_w(), whole->data_h()) > kLongestSide)
    return nullptr;
  Turn turn = camera_turn(start);
  turn.quarters = (turn.quarters + quarters) % 4;
  if (turn != Turn{}) whole = turned_copy(*whole, turn);

  auto picture = std::make_shared<Picture>();
  picture->drawing_ = format == Format::Svg;
  picture->sizes_.push_back(std::move(whole));
  while (true) {
    const N_RGB_Image &last = *picture->sizes_.back();
    if (std::min(last.data_w(), last.data_h()) < kSmallest) break;
    std::unique_ptr<N_Image> half(last.copy(last.data_w() / 2, last.data_h() / 2));
    if (!dynamic_cast<N_RGB_Image *>(half.get()) || half->fail()) break;
    picture->sizes_.emplace_back(static_cast<N_RGB_Image *>(half.release()));
  }
  return picture;
}

void Picture::draw(int x, int y, int width, int height) {
  std::size_t at = 0;
  while (at + 1 < sizes_.size() && sizes_[at + 1]->data_w() >= width && sizes_[at + 1]->data_h() >= height) ++at;
  sizes_[at]->scale(std::max(width, 1), std::max(height, 1), 0, 1);
  sizes_[at]->draw(x, y);
}

}  // namespace nexo
