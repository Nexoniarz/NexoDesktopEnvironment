// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The monitors as they stand on the desk, small. They can be dragged.
#pragma once

#include <NTK/N_Widget.H>

#include <functional>
#include <vector>

#include "displays.hpp"

namespace nexo {

class DisplayMap : public N_Widget {
 public:
  struct Handlers {
    std::function<void(std::size_t)> chosen;
    std::function<void(std::size_t, int x, int y)> moved;  // to there on the screen
  };
  DisplayMap(int x, int y, int w, int h, std::vector<nde::Display> displays, std::size_t chosen, Handlers handlers);

  int handle(int event) override;

 protected:
  void draw() override;

 private:
  struct Box {
    int x, y, w, h;
  };
  Box place(const nde::Display &display) const;

  const std::vector<nde::Display> displays_;
  std::size_t chosen_;
  const Handlers handlers_;
  double scale_ = 1;
  int origin_x_ = 0, origin_y_ = 0;  // where the corner of the screen is
  bool dragging_ = false;
  int start_x_ = 0, start_y_ = 0, off_x_ = 0, off_y_ = 0;
};

}  // namespace nexo
