// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The two ways to bring a picture to the screen.
#pragma once

#include <memory>
#include <string>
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
  void paint(const std::vector<Quad> &quads, Font &font, int width, int height);
  void forget_atlas() { atlas_size_ = 0; }  // for another font

 private:
  unsigned program_ = 0, array_ = 0, buffer_ = 0, texture_ = 0;
  int size_place_ = -1, atlas_size_ = 0;
};

// Without it: the same into a picture in memory, RGB.
void paint_software(const std::vector<Quad> &quads, Font &font, int width, int height,
                    std::vector<unsigned char> &pixels);

}  // namespace nexo
