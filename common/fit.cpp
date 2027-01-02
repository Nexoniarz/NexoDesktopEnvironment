// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "fit.hpp"

#include <NTK/N_Scroll.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <vector>

namespace nde {

namespace {

constexpr int kFrame = 44;  // the title bar and the lower border, with some room to spare
constexpr int kLeast = 160;  // whatever the screen says; less can't be used

struct Room {
  int w = 0, h = 0;
};

Room room() {
  int x = 0, y = 0;
  Room out;
  Ntk::screen_work_area(x, y, out.w, out.h);
  return {std::max(out.w, kLeast), std::max(out.h - kFrame, kLeast)};
}

}  // namespace

int most_height() { return room().h; }

void fit_to_screen(N_Window &window) {
  const Room most = room();
  if (window.w() > most.w || window.h() > most.h) window.size(std::min(window.w(), most.w), std::min(window.h(), most.h));
}

void fit_contents(N_Window &window, int height, int foot) {
  const int most = std::min(height, most_height());
  window.resizable(nullptr);  // the parts stay where they are
  window.size(window.w(), most);
  if (most < height) {
    std::vector<N_Widget *> above;
    for (int i = 0; i < window.children(); ++i) {
      N_Widget *part = window.child(i);
      if (part->y() < height - foot) above.push_back(part);
      else part->position(part->x(), part->y() - (height - most));
    }
    N_Group *before = N_Group::current();
    N_Group::current(nullptr);
    auto *scroll = new N_Scroll(0, 0, window.w(), most - foot);
    N_Group::current(before);
    scroll->type(N_Scroll::VERTICAL);
    scroll->box(NTK_NO_BOX);
    for (N_Widget *part : above) scroll->add(part);
    window.insert(*scroll, 0);  // the keyboard goes there first, as without it
  }
  window.size_range(window.w(), most, window.w(), most);
}

}  // namespace nde
