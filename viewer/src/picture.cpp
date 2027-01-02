// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "picture.hpp"

#include <NTK/N_Anim_GIF_Image.H>
#include <NTK/N_BMP_Image.H>
#include <NTK/N_GIF_Image.H>
#include <NTK/N_ICO_Image.H>
#include <NTK/N_JPEG_Image.H>
#include <NTK/N_PNG_Image.H>
#include <NTK/N_SVG_Image.H>
#include <NTK/N_XPM_Image.H>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <system_error>
#include <utility>

#include "decoders.hpp"
#include "pictures.hpp"

namespace nexo {

namespace {

constexpr int kSmallest = 256;          // no smaller sizes are made of one like this
constexpr int kDrawingSide = 2048;      // of an SVG, which has no size of its own
constexpr std::uintmax_t kLargestFile = std::uintmax_t{2} * 1024 * 1024 * 1024;

using Image = std::unique_ptr<N_RGB_Image>;
struct Shown {
  Image image;
  double seconds = 0;
};

std::vector<unsigned char> read_file(const std::filesystem::path &file) {
  std::error_code error;
  if (!std::filesystem::is_regular_file(file, error)) return {};  // a pipe would never end
  const std::uintmax_t size = std::filesystem::file_size(file, error);
  if (error || size == 0 || size > kLargestFile) return {};
  std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
  std::ifstream in(file, std::ios::binary);
  in.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));  // char may alias everything
  bytes.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  return bytes;
}

bool is_good(const N_RGB_Image *image) {
  return image && !image->fail() && image->array && image->data_w() > 0 && image->data_h() > 0 && image->d() >= 1 &&
         std::max(image->data_w(), image->data_h()) <= kLongestSide;
}

Image from_points(std::unique_ptr<uchar[]> points, int w, int h, int depth) {
  auto image = std::make_unique<N_RGB_Image>(points.get(), w, h, depth);
  points.release();        // it is the picture's now
  image->alloc_array = 1;  // which deletes it
  return image;
}

Image turned_copy(const N_RGB_Image &from, Turn turn) {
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
  return from_points(std::move(points), to_w, to_h, depth);
}

// Only what fits into the memory moves; else the first one stands still.
std::vector<Shown> decode_gif(const std::filesystem::path &file, Bytes bytes, std::size_t most) {
  std::vector<Shown> out;
  constexpr std::size_t kSizes = 10;
  if (bytes.size() < kSizes) return out;
  const auto side = [&bytes](std::size_t at) { return std::size_t{bytes[at]} | std::size_t{bytes[at + 1]} << 8; };
  const std::size_t count = count_gif_frames(bytes), each = side(6) * side(8) * Points::kDepth;
  if (most > 1 && count > 1 && each > 0 && count <= kMostAnimated / each) {
    N_Anim_GIF_Image moving(file.c_str(), static_cast<N_Widget *>(nullptr),
                            N_Anim_GIF_Image::DONT_START | N_Anim_GIF_Image::DONT_RESIZE_CANVAS | N_Anim_GIF_Image::DONT_SET_AS_IMAGE);
    for (int i = 0; moving.valid() && i < moving.frames(); ++i) {
      const auto *frame = dynamic_cast<const N_RGB_Image *>(moving.image(i));
      if (!is_good(frame)) break;
      out.push_back({turned_copy(*frame, {}), shown_for(moving.delay(i))});
    }
    if (!out.empty()) return out;
  }
  const N_GIF_Image gif(file.c_str());
  if (!gif.fail() && gif.w() > 0 && gif.h() > 0) out.push_back({std::make_unique<N_RGB_Image>(&gif)});
  return out;
}

Image decode_drawing(const std::filesystem::path &file) {
  auto drawing = std::make_unique<N_SVG_Image>(file.c_str());
  if (drawing->fail() || drawing->w() <= 0 || drawing->h() <= 0) return nullptr;
  drawing->resize(kDrawingSide, kDrawingSide);  // keeps its proportions
  return drawing;
}

Image decode_pixmap(const std::filesystem::path &file) {
  const N_XPM_Image pixmap(file.c_str());
  return pixmap.fail() || pixmap.w() <= 0 || pixmap.h() <= 0 ? nullptr : std::make_unique<N_RGB_Image>(&pixmap);
}

std::vector<Shown> from_library(Decoded decoded, Turn &turn) {
  std::vector<Shown> out;
  turn = decoded.turn;
  for (Points &p : decoded.frames) out.push_back({from_points(std::move(p.rgba), p.w, p.h, Points::kDepth), p.seconds});
  return out;
}

std::vector<Shown> decode(const std::filesystem::path &file, Bytes bytes, Format format, std::size_t most, Turn &turn) {
  switch (format) {
    case Format::Webp: return from_library(decode_webp(bytes, most), turn);
    case Format::Avif: return from_library(decode_avif(bytes, most), turn);
    case Format::Tiff: return from_library(decode_tiff(bytes), turn);
    case Format::Netpbm: return from_library(decode_netpbm(bytes), turn);
    case Format::Qoi: return from_library(decode_qoi(bytes), turn);
    case Format::Gif: return decode_gif(file, bytes, most);
    default: break;
  }
  std::vector<Shown> out(1);
  Image &image = out.front().image;
  if (format == Format::Png) image = std::make_unique<N_PNG_Image>(file.c_str());
  else if (format == Format::Bmp) image = std::make_unique<N_BMP_Image>(file.c_str());
  else if (format == Format::Ico) image = std::make_unique<N_ICO_Image>(file.c_str());
  else if (format == Format::Svg) image = decode_drawing(file);
  else if (format == Format::Xpm) image = decode_pixmap(file);
  else if (format == Format::Jpeg) {
    image = std::make_unique<N_JPEG_Image>(file.c_str());
    turn = camera_turn(bytes);
  }
  return out;
}

void add_sizes(std::vector<Image> &sizes) {
  while (std::min(sizes.back()->data_w(), sizes.back()->data_h()) >= kSmallest) {
    const N_RGB_Image &last = *sizes.back();
    std::unique_ptr<N_Image> half(last.copy(last.data_w() / 2, last.data_h() / 2));
    if (!dynamic_cast<N_RGB_Image *>(half.get()) || half->fail()) return;
    sizes.emplace_back(static_cast<N_RGB_Image *>(half.release()));
  }
}

}  // namespace

std::shared_ptr<Picture> Picture::read(const std::filesystem::path &file, int quarters) {
  const std::vector<unsigned char> bytes = read_file(file);
  const Format format = format_of(bytes, file);
  Turn turn;
  std::vector<Shown> decoded = decode(file, bytes, format, kAllPictures, turn);
  turn.quarters = (turn.quarters + quarters) % 4;
  auto picture = std::make_shared<Picture>();
  picture->drawing_ = format == Format::Svg;
  for (Shown &shown : decoded) {
    if (!is_good(shown.image.get())) break;
    if (turn != Turn{}) shown.image = turned_copy(*shown.image, turn);
    Frame frame;
    frame.seconds = shown.seconds;
    frame.sizes.push_back(std::move(shown.image));
    picture->frames_.push_back(std::move(frame));
  }
  if (picture->frames_.empty()) return nullptr;
  if (!picture->moves()) add_sizes(picture->frames_.front().sizes);  // of all of an animation it would be too much
  return picture;
}

std::unique_ptr<N_RGB_Image> Picture::first(const std::filesystem::path &file) {
  const std::vector<unsigned char> bytes = read_file(file);
  Turn turn;
  std::vector<Shown> decoded = decode(file, bytes, format_of(bytes, file), 1, turn);
  if (decoded.empty() || !is_good(decoded.front().image.get())) return nullptr;
  return turn == Turn{} ? std::move(decoded.front().image) : turned_copy(*decoded.front().image, turn);
}

double Picture::next() {
  for (const auto &size : frames_[now_].sizes) size->uncache();  // or the server would keep all of them
  now_ = (now_ + 1) % frames_.size();
  return frames_[now_].seconds;
}

void Picture::draw(int x, int y, int width, int height) {
  const auto &sizes = frames_[now_].sizes;
  std::size_t at = 0;
  while (at + 1 < sizes.size() && sizes[at + 1]->data_w() >= width && sizes[at + 1]->data_h() >= height) ++at;
  sizes[at]->scale(std::max(width, 1), std::max(height, 1), 0, 1);
  sizes[at]->draw(x, y);
}

}  // namespace nexo
