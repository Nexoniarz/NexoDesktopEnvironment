// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The picture or the pattern behind everything, kept as it is drawn.
#pragma once

#include <NTK/platform_types.h>

#include <string>

#include "colours.hpp"

namespace nde {

struct WallpaperStyle {
  std::string picture;       // a file; empty for the pattern
  std::string fit = "fill";  // fill, fit, center, stretch, tile
  Pattern pattern = Pattern::Waves;
  Hue hue = Hue::Blue;
  bool operator==(const WallpaperStyle &) const = default;
};

class Wallpaper {
 public:
  Wallpaper() = default;
  ~Wallpaper();
  Wallpaper(const Wallpaper &) = delete;
  Wallpaper &operator=(const Wallpaper &) = delete;

  // Before the window is drawn: here a picture file is read.
  // `scale` makes it as a screen would look that is shown smaller.
  void prepare(const WallpaperStyle &style, int w, int h, double scale = 1);
  void draw(int x, int y, int w, int h) const;
  bool outdated() const;  // made for other colours than those in use
  bool has_picture() const { return has_picture_; }  // and not the pattern in its place

 private:
  bool draw_picture(const WallpaperStyle &style, int w, int h, double scale) const;

  N_Offscreen drawn_{};
  bool has_picture_ = false;
  Hue hue_ = Hue::Blue;
  unsigned ground_ = 0;  // in the colours that it was made with
};

}  // namespace nde
