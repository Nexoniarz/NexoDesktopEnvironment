// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "display_map.hpp"

#include <NTK/N_Group.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "look.hpp"
#include "text.hpp"

namespace nexo {

DisplayMap::DisplayMap(int x, int y, int w, int h, std::vector<nde::Display> displays, std::size_t chosen,
                       Handlers handlers)
    : N_Widget(x, y, w, h), displays_(std::move(displays)), chosen_(chosen), handlers_(std::move(handlers)) {
  int left = 0, top = 0, right = 1, bottom = 1;
  bool first = true;
  for (const nde::Display &d : displays_) {
    if (!d.on) continue;
    left = first ? d.x : std::min(left, d.x);
    top = first ? d.y : std::min(top, d.y);
    right = first ? d.x + d.width() : std::max(right, d.x + d.width());
    bottom = first ? d.y + d.height() : std::max(bottom, d.y + d.height());
    first = false;
  }
  constexpr double kPart = 0.7;  // the rest is room to drag them to
  scale_ = kPart * std::min(static_cast<double>(w) / std::max(right - left, 1),
                            static_cast<double>(h) / std::max(bottom - top, 1));
  origin_x_ = static_cast<int>((w - (right - left) * scale_) / 2 - left * scale_);
  origin_y_ = static_cast<int>((h - (bottom - top) * scale_) / 2 - top * scale_);
}

DisplayMap::Box DisplayMap::place(const nde::Display &d) const {
  const auto scaled = [this](int length) { return static_cast<int>(std::lround(length * scale_)); };
  return {x() + origin_x_ + scaled(d.x), y() + origin_y_ + scaled(d.y), std::max(scaled(d.width()), 1),
          std::max(scaled(d.height()), 1)};
}

void DisplayMap::draw() {
  n_rectf(x(), y(), w(), h(), parent()->color());
  N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), N_Relief::color(RELIEF_WELL));
  n_push_clip(x(), y(), w(), h());
  const auto paint = [this](std::size_t i) {
    const nde::Display &d = displays_[i];
    if (!d.on) return;
    const bool chosen = i == chosen_;
    Box b = place(d);
    if (chosen && dragging_) {
      b.x += off_x_;
      b.y += off_y_;
    }
    constexpr int kSpace = 2, kBar = 6;
    const double round = nde::corner_of(b.h);
    const N_Color ground = N_Relief::color(chosen ? RELIEF_ACCENT : RELIEF_LINE);
    N_Theme::fill_rounded(b.x + kSpace, b.y + kSpace, b.w - 2 * kSpace, b.h - 2 * kSpace, round, ground);
    N_Theme::fill_rounded(b.x + kSpace + 2, b.y + kSpace + 2, b.w - 2 * kSpace - 4, b.h - 2 * kSpace - 4, std::max(round - 2, 0.0),
                          N_Relief::color(RELIEF_PLANE));
    if (d.primary)  // the one with the taskbar
      N_Theme::fill_rounded(b.x + 12, b.y + b.h - kBar - 9, b.w - 24, kBar, nde::corner_of(kBar),
                            N_Relief::color(RELIEF_ACCENT));
    n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_color(N_Relief::color(RELIEF_TEXT));
    n_draw(nde::printable(d.name).c_str(), b.x, b.y, b.w, b.h, NTK_ALIGN_CENTER | NTK_ALIGN_CLIP, nullptr, 0);
  };
  for (std::size_t i = 0; i < displays_.size(); ++i)
    if (i != chosen_) paint(i);
  if (chosen_ < displays_.size()) paint(chosen_);  // on top, as it may be on its way
  n_pop_clip();
}

int DisplayMap::handle(int event) {
  constexpr int kStill = 4;  // pixels that a hand moves without meaning it
  switch (event) {
    case NTK_PUSH:
      for (std::size_t i = 0; i < displays_.size(); ++i) {
        const Box b = place(displays_[i]);
        if (!displays_[i].on || !Ntk::event_inside(b.x, b.y, b.w, b.h)) continue;
        chosen_ = i;
        start_x_ = Ntk::event_x();
        start_y_ = Ntk::event_y();
        redraw();
        return 1;
      }
      return 0;
    case NTK_DRAG:
      off_x_ = Ntk::event_x() - start_x_;
      off_y_ = Ntk::event_y() - start_y_;
      dragging_ = dragging_ || std::abs(off_x_) > kStill || std::abs(off_y_) > kStill;
      redraw();
      return 1;
    case NTK_RELEASE:
      if (std::exchange(dragging_, false)) {
        const nde::Display &d = displays_[chosen_];
        handlers_.moved(chosen_, d.x + static_cast<int>(std::lround(off_x_ / scale_)),
                        d.y + static_cast<int>(std::lround(off_y_ / scale_)));
      } else {
        handlers_.chosen(chosen_);
      }
      return 1;
    default: return N_Widget::handle(event);
  }
}

}  // namespace nexo
