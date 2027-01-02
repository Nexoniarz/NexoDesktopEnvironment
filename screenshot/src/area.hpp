// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The screen as it was, darker, to draw a rectangle over the part that is wanted.
#pragma once

#include <NTK/N_Double_Window.H>
#include <NTK/N_RGB_Image.H>

#include <memory>
#include <optional>

#include "grab.hpp"

namespace nde {

class AreaWindow : public N_Double_Window {
 public:
  explicit AreaWindow(const Shot &shot);

  // Shows it until something was chosen; nullopt if nothing was.
  std::optional<Area> choose();

 protected:
  void draw() override;
  int handle(int event) override;

 private:
  Area chosen() const;  // in the units of the window
  bool grab();          // the pointer and the keyboard

  const Shot &shot_;
  std::vector<unsigned char> dark_;
  std::unique_ptr<N_RGB_Image> bright_picture_, dark_picture_;
  int from_x_ = 0, from_y_ = 0, to_x_ = 0, to_y_ = 0;
  bool dragging_ = false, done_ = false, all_ = false, taken_ = false;
};

}  // namespace nde
