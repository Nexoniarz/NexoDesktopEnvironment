// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Pictures out of the bytes that programs send. All of it is from outside:
// the size is checked before there is memory for it.
#include <png.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "images.hpp"

namespace nexo::vt {

namespace {

constexpr int kBand = 6;  // rows of pixels in one letter of a sixel picture

struct Rgb {
  std::uint8_t r = 0, g = 0, b = 0;
};

std::uint8_t of_percent(int n) { return static_cast<std::uint8_t>((std::clamp(n, 0, 100) * 255 + 50) / 100); }

// DEC's: blue is at 0 degrees.
Rgb of_hls(int hue, int lightness, int saturation) {
  const double h = (std::clamp(hue, 0, 360) + 240) % 360 / 60.0;
  const double l = std::clamp(lightness, 0, 100) / 100.0, s = std::clamp(saturation, 0, 100) / 100.0;
  const double chroma = (1 - std::abs(2 * l - 1)) * s, x = chroma * (1 - std::abs(std::fmod(h, 2.0) - 1));
  const std::array<std::array<double, 3>, 6> parts{
      {{chroma, x, 0}, {x, chroma, 0}, {0, chroma, x}, {0, x, chroma}, {x, 0, chroma}, {chroma, 0, x}}};
  const auto &part = parts[std::min(static_cast<std::size_t>(h), std::size_t{5})];
  const auto byte = [&](double v) { return static_cast<std::uint8_t>(std::lround((v + l - chroma / 2) * 255)); };
  return {byte(part[0]), byte(part[1]), byte(part[2])};
}

// Goes through a sixel picture; `paint` gets each column of six pixels.
class Sixels {
 public:
  explicit Sixels(std::string_view data) : data_(data) {
    // The colours of a VT340, in percent.
    constexpr std::array<std::array<int, 3>, 16> kFirst{
        {{0, 0, 0},    {20, 20, 80}, {80, 13, 13}, {20, 80, 20}, {80, 20, 80}, {20, 80, 80}, {80, 80, 20}, {53, 53, 53},
         {26, 26, 26}, {33, 33, 60}, {60, 26, 26}, {33, 60, 33}, {60, 33, 60}, {33, 60, 60}, {60, 60, 33}, {80, 80, 80}}};
    for (std::size_t i = 0; i < kFirst.size(); ++i)
      colours_[i] = {of_percent(kFirst[i][0]), of_percent(kFirst[i][1]), of_percent(kFirst[i][2])};
  }

  template <typename Paint>
  void go(const Paint &paint) {
    int x = 0, y = 0, repeat = 1;
    while (at_ < data_.size() && y < kLargestSide) {
      const char c = data_[at_++];
      if (c >= '?' && c <= '~') {
        const int count = std::clamp(repeat, 0, kLargestSide - x);
        if (count > 0) paint(x, y, count, c - '?', colours_[colour_]);
        x += count;
        repeat = 1;
      } else if (c == '!') {
        repeat = number();
      } else if (c == '#') {
        choose();
      } else if (c == '$') {
        x = 0;
      } else if (c == '-') {
        x = 0;
        y += kBand;
      } else if (c == '"') {
        std::array<int, 4> size{};
        numbers(size);
        if (good_size(size[2], size[3])) {
          width = size[2];
          height = size[3];
        }
      }
    }
  }

  int width = 0, height = 0;  // as the picture says itself; it may have more

 private:
  int number() {
    int out = 0;
    while (at_ < data_.size() && data_[at_] >= '0' && data_[at_] <= '9')
      out = std::min(out * 10 + (data_[at_++] - '0'), kLargestSide);
    return out;
  }
  template <std::size_t N>
  std::size_t numbers(std::array<int, N> &out) {
    std::size_t count = 0;
    while (count < N) {
      out[count++] = number();
      if (at_ >= data_.size() || data_[at_] != ';') break;
      ++at_;
    }
    return count;
  }
  void choose() {
    std::array<int, 5> n{};
    const std::size_t count = numbers(n);
    colour_ = static_cast<std::size_t>(n[0]) % colours_.size();
    if (count < n.size()) return;
    if (n[1] == 1) colours_[colour_] = of_hls(n[2], n[3], n[4]);
    if (n[1] == 2) colours_[colour_] = {of_percent(n[2]), of_percent(n[3]), of_percent(n[4])};
  }

  std::string_view data_;
  std::size_t at_ = 0, colour_ = 0;
  std::array<Rgb, 1024> colours_{};
};

void premultiply(std::vector<std::uint8_t> &pixels) {
  for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
    for (std::size_t k = 0; k < 3; ++k)
      pixels[i + k] = static_cast<std::uint8_t>((pixels[i + k] * pixels[i + 3] + 127) / 255);
}

std::size_t bytes_of(int width, int height, int each) {
  return static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * static_cast<std::size_t>(each);
}

}  // namespace

bool good_size(std::int64_t width, std::int64_t height) {
  return width > 0 && height > 0 && width <= kLargestSide && height <= kLargestSide && width * height <= kMostPixels;
}

ImagePtr decode_sixel(std::string_view data) {
  // Once to see how large it is, and once more to draw.
  Sixels first(data);
  int width = 0, height = 0;
  first.go([&](int x, int y, int count, int bits, Rgb) {
    width = std::max(width, x + count);
    for (int k = kBand; k > 0; --k)
      if (bits >> (k - 1) & 1) {
        height = std::max(height, y + k);
        break;
      }
  });
  width = std::max(width, first.width);
  height = std::max(height, first.height);
  if (!good_size(width, height)) return nullptr;
  auto image = std::make_shared<Image>();
  image->width = width;
  image->height = height;
  image->pixels.resize(bytes_of(width, height, 4));
  Sixels(data).go([&](int x, int y, int count, int bits, Rgb colour) {
    for (int k = 0; k < kBand; ++k) {
      if (!(bits >> k & 1)) continue;
      std::uint8_t *to = &image->pixels[bytes_of(width, y + k, 4) + static_cast<std::size_t>(x) * 4];
      for (int i = 0; i < count; ++i, to += 4) {
        to[0] = colour.r;
        to[1] = colour.g;
        to[2] = colour.b;
        to[3] = 255;
      }
    }
  });
  return image;
}

ImagePtr decode_png(std::string_view data) {
  png_image png{};
  png.version = PNG_IMAGE_VERSION;
  if (!png_image_begin_read_from_memory(&png, data.data(), data.size())) return nullptr;
  std::shared_ptr<Image> image;
  if (good_size(png.width, png.height)) {
    png.format = PNG_FORMAT_RGBA;
    image = std::make_shared<Image>();
    image->width = static_cast<int>(png.width);
    image->height = static_cast<int>(png.height);
    image->pixels.resize(bytes_of(image->width, image->height, 4));
    if (!png_image_finish_read(&png, nullptr, image->pixels.data(), 0, nullptr)) image.reset();
  }
  png_image_free(&png);
  if (image) premultiply(image->pixels);
  return image;
}

ImagePtr image_of(std::string_view data, int width, int height, bool alpha) {
  const int each = alpha ? 4 : 3;
  if (!good_size(width, height) || data.size() != bytes_of(width, height, each)) return nullptr;
  auto image = std::make_shared<Image>();
  image->width = width;
  image->height = height;
  image->pixels.reserve(bytes_of(width, height, 4));
  for (std::size_t i = 0; i < data.size(); i += static_cast<std::size_t>(each)) {
    for (std::size_t k = 0; k < 3; ++k) image->pixels.push_back(static_cast<std::uint8_t>(data[i + k]));
    image->pixels.push_back(alpha ? static_cast<std::uint8_t>(data[i + 3]) : 255);
  }
  if (alpha) premultiply(image->pixels);
  return image;
}

std::optional<std::string> inflated(std::string_view data, std::size_t size) {
  std::string out(size, '\0');
  uLongf length = static_cast<uLongf>(size);
  const auto *from = reinterpret_cast<const Bytef *>(data.data());  // zlib's name for bytes
  auto *to = reinterpret_cast<Bytef *>(out.data());
  if (uncompress(to, &length, from, static_cast<uLong>(data.size())) != Z_OK || length != size) return std::nullopt;
  return out;
}

std::string from_base64(std::string_view text) {
  std::string out;
  out.reserve(text.size() / 4 * 3);
  std::uint32_t bits = 0;
  int have = 0;
  for (const char c : text) {
    int value = -1;
    if (c >= 'A' && c <= 'Z') value = c - 'A';
    else if (c >= 'a' && c <= 'z') value = c - 'a' + 26;
    else if (c >= '0' && c <= '9') value = c - '0' + 52;
    else if (c == '+' || c == '-') value = 62;
    else if (c == '/' || c == '_') value = 63;
    if (c == '=') bits = 0, have = 0;  // the next part starts anew
    if (value < 0) continue;
    bits = bits << 6 | static_cast<std::uint32_t>(value);
    have += 6;
    if (have < 8) continue;
    have -= 8;
    out += static_cast<char>(static_cast<unsigned char>(bits >> have & 0xffU));
  }
  return out;
}

}  // namespace nexo::vt
