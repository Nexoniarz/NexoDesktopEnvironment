// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "view.hpp"

#include <algorithm>

namespace nexo {

namespace {

constexpr double kLeast = 0.05, kMost = 16;
constexpr double kLongest = 30000;  // on the screen: coordinates in X have 16 bits

// In the middle if there is room, or else without a gap at the edges.
double inside(double at, double length, double room) {
  return length <= room ? (room - length) / 2 : std::clamp(at, room - length, 0.0);
}

}  // namespace

double View::fitting() const { return std::min({1.0, room_w_ / w_, room_h_ / h_}); }

void View::picture(int w, int h) {
  w_ = std::max(w, 1);
  h_ = std::max(h, 1);
  fit();
}

void View::room(int w, int h) {
  // What was in the middle stays there.
  left_ += (w - room_w_) / 2;
  top_ += (h - room_h_) / 2;
  room_w_ = std::max(w, 1);
  room_h_ = std::max(h, 1);
  if (fits_) fit();
  else keep_inside();
}

void View::fit() {
  fits_ = true;
  zoom_ = fitting();
  keep_inside();
}

void View::zoom(double factor, double x, double y) {
  const double least = std::min(kLeast, fitting());
  const double wanted = std::clamp(zoom_ * factor, least, std::max(least, std::min(kMost, kLongest / std::max(w_, h_))));
  left_ = x - (x - left_) * wanted / zoom_;
  top_ = y - (y - top_) * wanted / zoom_;
  zoom_ = wanted;
  fits_ = false;
  keep_inside();
}

void View::zoom_to(double wanted) { zoom(wanted / zoom_, room_w_ / 2, room_h_ / 2); }

void View::drag(double dx, double dy) {
  left_ += dx;
  top_ += dy;
  keep_inside();
}

void View::keep_inside() {
  left_ = inside(left_, width(), room_w_);
  top_ = inside(top_, height(), room_h_);
}

}  // namespace nexo
