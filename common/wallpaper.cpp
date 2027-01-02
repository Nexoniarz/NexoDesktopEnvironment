// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "wallpaper.hpp"

#include <NTK/N_Relief.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cstdio>
#include <memory>

#include "backdrop.hpp"

namespace nde {

namespace {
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

void Wallpaper::draw(int x, int y, int w, int h) const {
  if (drawn_) n_copy_offscreen(x, y, w, h, drawn_, 0, 0);
  else n_rectf(x, y, w, h, N_Relief::rgb(RELIEF_GROUND));
}

}  // namespace nde
