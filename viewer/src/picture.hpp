// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A picture read from a file, also in smaller sizes: drawing a large one small
// at once would only look at some of its points. Or an animation.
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

  // Only the first one of an animation, for a small picture. nullptr if it can't be shown.
  static std::unique_ptr<N_RGB_Image> first(const std::filesystem::path &file);

  int w() const { return frames_.front().sizes.front()->data_w(); }
  int h() const { return frames_.front().sizes.front()->data_h(); }
  bool moves() const { return frames_.size() > 1; }
  double next();  // goes on to the next one, after the last to the first; how long it is shown
  bool is_drawing() const { return drawing_; }  // an SVG: any size is right
  void draw(int x, int y, int w, int h);

 private:
  bool drawing_ = false;
  struct Frame {
    std::vector<std::unique_ptr<N_RGB_Image>> sizes;  // each half of the one before
    double seconds = 0;
  };
  std::vector<Frame> frames_;
  std::size_t now_ = 0;
};

}  // namespace nexo
