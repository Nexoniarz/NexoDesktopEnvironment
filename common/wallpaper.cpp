// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "wallpaper.hpp"

#include <NTK/N_Relief.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

#include "backdrop.hpp"

namespace nde {

namespace {
constexpr int kChannels = 3;

// The mean of each pixel and those beside it, along one direction.
void blur_line(std::vector<unsigned char> &pixels, std::size_t from, std::size_t step, int count, int radius) {
  std::vector<unsigned char> line(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) line[static_cast<std::size_t>(i)] = pixels[from + static_cast<std::size_t>(i) * step];
  const auto at = [&](int i) { return static_cast<int>(line[static_cast<std::size_t>(std::clamp(i, 0, count - 1))]); };
  int sum = 0;
  for (int i = -radius; i <= radius; ++i) sum += at(i);
  for (int i = 0; i < count; ++i) {
    pixels[from + static_cast<std::size_t>(i) * step] = static_cast<unsigned char>(sum / (2 * radius + 1));
    sum += at(i + radius + 1) - at(i - radius);
  }
}

// Made smaller first: nobody sees the difference, and it takes a fraction of the time.
std::vector<unsigned char> blurred(const unsigned char *pixels, int w, int h) {
  constexpr int kStep = 8, kRadius = 2, kTimes = 3;  // three times is close to a Gaussian one
  const int sw = (w + kStep - 1) / kStep, sh = (h + kStep - 1) / kStep;
  const auto index = [](int x, int y, int width) { return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * kChannels; };
  std::vector<unsigned char> small(index(0, sh, sw)), out(index(0, h, w));
  for (int y = 0; y < sh; ++y)
    for (int x = 0; x < sw; ++x)
      for (std::size_t c = 0; c < kChannels; ++c) {
        int sum = 0, count = 0;
        for (int py = y * kStep; py < std::min((y + 1) * kStep, h); ++py)
          for (int px = x * kStep; px < std::min((x + 1) * kStep, w); ++px, ++count) sum += pixels[index(px, py, w) + c];
        small[index(x, y, sw) + c] = static_cast<unsigned char>(sum / count);
      }
  for (int time = 0; time < kTimes; ++time)
    for (std::size_t c = 0; c < kChannels; ++c) {
      for (int y = 0; y < sh; ++y) blur_line(small, index(0, y, sw) + c, kChannels, sw, kRadius);
      for (int x = 0; x < sw; ++x) blur_line(small, index(x, 0, sw) + c, index(0, 1, sw), sh, kRadius);
    }
  // Back to its size, smoothly between the middles of the small pixels.
  struct Between {
    int first, second, part;  // part: of the second one, in 1/256
  };
  const auto between = [](int at, int count) {
    constexpr int kWhole = 256;
    const int place = std::max((2 * at + 1 - kStep) * kWhole / (2 * kStep), 0), first = std::min(place / kWhole, count - 1);
    return Between{first, std::min(first + 1, count - 1), place % kWhole};
  };
  for (int y = 0; y < h; ++y) {
    const Between v = between(y, sh);
    for (int x = 0; x < w; ++x) {
      const Between u = between(x, sw);
      for (std::size_t c = 0; c < kChannels; ++c) {
        const auto mix = [&](int row) { return small[index(u.first, row, sw) + c] * (256 - u.part) + small[index(u.second, row, sw) + c] * u.part; };
        out[index(x, y, w) + c] = static_cast<unsigned char>((mix(v.first) * (256 - v.part) + mix(v.second) * v.part) >> 16);
      }
    }
  }
  return out;
}

struct ReleaseImage {
  void operator()(N_Shared_Image *image) const noexcept { image->release(); }
};
}  // namespace

Wallpaper::~Wallpaper() {
  if (drawn_) n_delete_offscreen(drawn_);
}

void Wallpaper::prepare(const WallpaperStyle &style, int w, int h, double scale) {
  if (drawn_) n_delete_offscreen(drawn_);
  drawn_ = {};
  has_picture_ = false;
  hue_ = style.hue;
  ground_ = ground_colour(hue_);
  w_ = w;
  h_ = h;
  if (w <= 0 || h <= 0) return;
  drawn_ = n_create_offscreen(w, h);
  if (!drawn_) return;
  n_begin_offscreen(drawn_);
  has_picture_ = !style.picture.empty() && draw_picture(style, w, h, scale);
  if (!has_picture_) draw_pattern(style.pattern, style.hue, 0, 0, w, h);
  n_end_offscreen();
}

bool Wallpaper::outdated() const { return ground_ != ground_colour(hue_); }

bool Wallpaper::draw_picture(const WallpaperStyle &style, int w, int h, double scale) const {
  // Released afterwards, so that a changed file is read again.
  const std::unique_ptr<N_Shared_Image, ReleaseImage> image(N_Shared_Image::get(style.picture.c_str()));
  if (!image || image->fail() || image->w() <= 0 || image->h() <= 0) {
    std::fprintf(stderr, "nde: cannot read the picture %s\n", style.picture.c_str());
    return false;
  }
  n_rectf(0, 0, w, h, ground_colour(style.hue));  // around a small one, and behind a transparent one
  const double iw = image->w(), ih = image->h();
  const auto put = [&](double scale_x, double scale_y) {
    const int pw = std::max(static_cast<int>(iw * scale_x + 0.5), 1);
    const int ph = std::max(static_cast<int>(ih * scale_y + 0.5), 1);
    image->scale(pw, ph, 0, 1);
    image->draw((w - pw) / 2, (h - ph) / 2);
  };
  if (style.fit == "tile") {
    if (scale != 1)
      image->scale(std::max(static_cast<int>(iw * scale), 1), std::max(static_cast<int>(ih * scale), 1), 0, 1);
    for (int y = 0; y < h; y += image->h())
      for (int x = 0; x < w; x += image->w()) image->draw(x, y);
  } else if (style.fit == "center") {
    put(scale, scale);
  } else if (style.fit == "stretch") {
    put(w / iw, h / ih);
  } else {
    const double both = style.fit == "fit" ? std::min(w / iw, h / ih) : std::max(w / iw, h / ih);
    put(both, both);
  }
  return true;
}

void Wallpaper::soften(bool blur, double darker) {
  if (!drawn_) return;
  n_begin_offscreen(drawn_);
  // NOLINTNEXTLINE(*-avoid-c-arrays): that is how it was made
  const std::unique_ptr<unsigned char[]> read(n_read_image(nullptr, 0, 0, w_, h_));
  if (read) {
    std::vector<unsigned char> pixels = blur ? blurred(read.get(), w_, h_)
                                             : std::vector<unsigned char>(read.get(), read.get() + static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_) * kChannels);
    for (unsigned char &value : pixels) value = static_cast<unsigned char>(value * (1 - std::clamp(darker, 0.0, 1.0)));
    n_draw_image(pixels.data(), 0, 0, w_, h_, kChannels);
  }
  n_end_offscreen();
}

void Wallpaper::draw_part(int x, int y, int w, int h, int from_x, int from_y) const {
  if (drawn_) n_copy_offscreen(x, y, w, h, drawn_, from_x, from_y);
  else n_rectf(x, y, w, h, N_Relief::rgb(RELIEF_GROUND));
}

void Wallpaper::draw(int x, int y, int w, int h) const {
  if (drawn_) n_copy_offscreen(x, y, w, h, drawn_, 0, 0);
  else n_rectf(x, y, w, h, N_Relief::rgb(RELIEF_GROUND));
}

}  // namespace nde
