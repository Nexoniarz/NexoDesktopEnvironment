// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// A picture read from a file, also in smaller sizes: drawing a large one small
// at once would only look at some of its points.
#pragma once

#include <NTK/N_RGB_Image.H>

#include <filesystem>
#include <memory>
#include <vector>

namespace nexo {

class Picture {
 public:
  // Can be done on another thread. nullptr if it can't be shown.
  // `quarters`: turned to the right, more than the camera says.
  static std::shared_ptr<Picture> read(const std::filesystem::path &file, int quarters);

  int w() const { return sizes_.front()->data_w(); }
  int h() const { return sizes_.front()->data_h(); }
  bool is_drawing() const { return drawing_; }  // an SVG: any size is right
  void draw(int x, int y, int w, int h);

 private:
  bool drawing_ = false;
  std::vector<std::unique_ptr<N_RGB_Image>> sizes_;  // each half of the one before
};

}  // namespace nexo
