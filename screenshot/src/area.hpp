// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The screen as it was, darker, to draw a rectangle over the part that is wanted. The rectangle
// stays, to be moved and made larger or smaller, until the user says that it is right.
#pragma once

#include <NTK/N_Double_Window.H>
#include <NTK/N_RGB_Image.H>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "grab.hpp"
#include "selection.hpp"

class N_Segmented;

namespace nde {

struct Choice {
  Area area;         // in pixels
  bool edit = false;  // draw on it, whatever is usual
  int delay = 0;     // seconds: then a new picture of the same place
};

class AreaWindow : public N_Double_Window {
 public:
  // `at_once`: the first rectangle is taken as soon as the button is let go.
  AreaWindow(const Shot &shot, std::vector<Area> windows, bool at_once);

  // Shows it until something was chosen; nullopt if nothing was.
  std::optional<Choice> choose();

 protected:
  void draw() override;
  int handle(int event) override;

 private:
  bool grab();  // the pointer and the keyboard
  void add_keys();
  void place_keys();
  void take(bool edit);
  void again();
  void press(int event);
  bool press_key();
  void point();                        // the cursor tells what a drag would do
  std::optional<Area> window_here() const;  // that a click would take
  void draw_edges(const Area &area) const;
  void draw_label(const std::string &text, int middle, int top) const;
  double scale() const;

  const Shot &shot_;
  const std::vector<Area> windows_;  // the upper ones first, in the units of this window
  const bool at_once_;
  std::vector<unsigned char> dark_;
  std::unique_ptr<N_RGB_Image> bright_picture_, dark_picture_;
  Selection selection_;
  N_Group *keys_ = nullptr;
  N_Segmented *delay_ = nullptr;
  std::optional<Choice> choice_;
  bool done_ = false;
};

// Counts down above the screen, and is gone in time not to be in the picture.
void count_down(int seconds);

}  // namespace nde
