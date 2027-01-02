// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "picture_file.hpp"

#include <NTK/N_Image_Surface.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <memory>

namespace nexo {

namespace {

struct ReleaseImage {
  void operator()(N_Shared_Image *image) const noexcept { image->release(); }
};

}  // namespace

vt::ImagePtr read_picture(const std::string &file) {
  constexpr double kLargest = 2560;  // more would only cost memory
  if (file.empty()) return nullptr;
  const std::unique_ptr<N_Shared_Image, ReleaseImage> image(N_Shared_Image::get(file.c_str()));
  if (!image || image->fail() || image->w() <= 0 || image->h() <= 0) return nullptr;
  const double scale = std::min(1.0, kLargest / std::max(image->w(), image->h()));
  const int w = std::max(static_cast<int>(image->w() * scale), 1), h = std::max(static_cast<int>(image->h() * scale), 1);
  image->scale(w, h, 0, 1);

  // Drawn, so that every kind (also SVG and those with few colours) ends as RGB.
  N_Image_Surface surface(w, h);
  N_Surface_Device::push_current(&surface);
  n_rectf(0, 0, w, h, NTK_BLACK);
  image->draw(0, 0);
  const std::unique_ptr<N_RGB_Image> drawn(surface.image());
  N_Surface_Device::pop_current();
  if (!drawn || drawn->d() < 3 || drawn->data_w() <= 0) return nullptr;
  const int width = drawn->data_w(), height = drawn->data_h(), depth = drawn->d();
  const std::size_t row = drawn->ld() ? static_cast<std::size_t>(drawn->ld())
                                      : static_cast<std::size_t>(width) * static_cast<std::size_t>(depth);
  const char *const data = drawn->data()[0];
  std::string rgb;
  rgb.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
      rgb.append(data + static_cast<std::size_t>(y) * row + static_cast<std::size_t>(x) * static_cast<std::size_t>(depth), 3);
  return vt::image_of(rgb, width, height, false);
}

}  // namespace nexo
