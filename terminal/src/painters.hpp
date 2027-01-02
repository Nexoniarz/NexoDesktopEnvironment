// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The two ways to bring a picture to the screen.
#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "picture.hpp"

namespace nexo {

// OpenGL 3.3: everything in one call. Its context has to be current for all of this.
class GlPainter {
 public:
  GlPainter();  // throws std::runtime_error if the driver can't do it
  ~GlPainter();
  GlPainter(const GlPainter &) = delete;
  GlPainter &operator=(const GlPainter &) = delete;
  void paint(const Picture &picture, Font &font, int width, int height);
  void forget_atlas() { atlas_size_ = 0; }  // for another font

 private:
  unsigned program_ = 0, array_ = 0, buffer_ = 0, texture_ = 0;
  int size_place_ = -1, atlas_size_ = 0;

  void paint(const Placed &one, int width, int height);
  void forget_unused(const Picture &picture);
  unsigned image_program_ = 0, image_array_ = 0;
  int image_to_ = -1, image_from_ = -1;
  std::unordered_map<const vt::Image *, std::pair<vt::ImagePtr, unsigned>> textures_;  // of the last picture
};

// Without it: the same into a picture in memory, RGB.
void paint_software(const Picture &picture, Font &font, int width, int height,
                    std::vector<unsigned char> &pixels);

}  // namespace nexo
