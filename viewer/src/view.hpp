// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Which part of a picture is seen, and how large. Without the toolkit.
#pragma once

namespace nexo {

class View {
 public:
  void picture(int w, int h);  // another one: all of it is seen
  void room(int w, int h);     // the window has another size
  void fit();
  // By a factor; what is at this point of the window stays there.
  void zoom(double factor, double x, double y);
  void zoom_to(double zoom);  // around the middle
  void drag(double dx, double dy);

  double zoom() const { return zoom_; }  // 1: a pixel is a pixel
  bool fits() const { return fits_; }    // and will with another size of the window
  // Where the picture is in the window.
  double left() const { return left_; }
  double top() const { return top_; }
  double width() const { return zoom_ * w_; }
  double height() const { return zoom_ * h_; }
  bool larger_than_room() const { return width() > room_w_ + 0.5 || height() > room_h_ + 0.5; }

 private:
  double fitting() const;
  void keep_inside();

  double w_ = 1, h_ = 1, room_w_ = 1, room_h_ = 1;
  double zoom_ = 1, left_ = 0, top_ = 0;
  bool fits_ = true;
};

}  // namespace nexo
