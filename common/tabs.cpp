// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "tabs.hpp"

#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>

#include "i18n.hpp"
#include "text.hpp"

namespace nde {

namespace {
constexpr int kGap = 4, kWidest = 240, kCross = 24, kAdd = 36, kFont = 13, kDot = 6;
}

Tabs::Tabs(int x, int y, int w, int h, Host host) : N_Widget(x, y, w, h), host_(std::move(host)) {}

void Tabs::show_tabs(std::vector<Tab> tabs, int chosen) {
  tabs_ = std::move(tabs);
  chosen_ = chosen;
  redraw();
}

int Tabs::tab_width() const {
  const int count = std::max(static_cast<int>(tabs_.size()), 1);
  return std::clamp((w() - 2 * kGap - kAdd) / count, 1, kWidest);
}

int Tabs::tab_at(int px) const {
  const int at = px - x() - kGap, count = static_cast<int>(tabs_.size());
  if (at < 0) return -1;
  if (at >= count * tab_width()) return at < count * tab_width() + kAdd ? count : -1;
  return at / tab_width();
}

bool Tabs::over_cross(int tab) const {
  const int right = x() + kGap + (tab + 1) * tab_width() - kGap;
  return tab_width() > 3 * kCross && Ntk::event_x() >= right - kCross && Ntk::event_x() < right;
}

void Tabs::draw() {
  n_push_clip(x(), y(), w(), h());
  const N_Color ground = N_Relief::color(RELIEF_GROUND);
  n_rectf(x(), y(), w(), h(), ground);
  const int width = tab_width(), radius = N_Relief::radius(RELIEF_RADIUS_KEY);
  const auto cross = [](int cx, int cy, int r) {
    n_line(cx - r, cy - r, cx + r, cy + r);
    n_line(cx - r, cy + r, cx + r, cy - r);
  };
  n_font(NTK_HELVETICA, kFont);
  for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
    const Tab &tab = tabs_[static_cast<std::size_t>(i)];
    const int left = x() + kGap + i * width, top = y() + kGap, wide = width - kGap, high = h() - 2 * kGap;
    if (i == chosen_ || i == below_)
      N_Theme::fill_rounded(left, top, wide, high, std::min(radius, high / 2),
                            N_Relief::color(i == chosen_ ? RELIEF_KEY : RELIEF_PLANE));
    if (i == drops_.over())
      N_Theme::line_rounded(left, top, wide, high, std::min(radius, high / 2), N_Relief::rgb(RELIEF_ACCENT), 2);
    n_color(N_Relief::color(i == chosen_ ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    const bool has_cross = width > 3 * kCross;
    int from = left + 10;
    if (tab.wants_look) {
      N_Theme::fill_rounded(from, top + (high - kDot) / 2.0, kDot, kDot, kDot / 2.0, N_Relief::color(RELIEF_ACCENT));
      n_color(N_Relief::color(RELIEF_TEXT));
      from += kDot + 6;
    }
    const int room = left + wide - from - (has_cross ? kCross : 4);
    if (room > 0)
      n_draw(shortened(tab.title, room).c_str(), from, top, room, high, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
    if (has_cross && (i == chosen_ || i == below_)) cross(left + wide - kCross / 2 - 2, top + high / 2, 3);
  }
  const int middle = x() + kGap + static_cast<int>(tabs_.size()) * width + kAdd / 2, line = y() + h() / 2;
  if (below_ == static_cast<int>(tabs_.size()))
    N_Theme::fill_rounded(middle - 14, line - 14, 28, 28, std::min(radius, 14), N_Relief::color(RELIEF_PLANE));
  n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
  n_line(middle - 5, line, middle + 5, line);
  n_line(middle, line - 5, middle, line + 5);
  n_pop_clip();
}

int Tabs::handle(int event) {
  const int tab = tab_at(Ntk::event_x()), count = static_cast<int>(tabs_.size());
  if (const auto used = drops_.handle(event, tab < count ? tab : -1, *this)) return *used;
  switch (event) {
    case NTK_ENTER:
    case NTK_MOVE:
    case NTK_LEAVE: {
      const int below = event == NTK_LEAVE ? -1 : tab;
      if (below == below_) return 1;
      below_ = below;
      if (below >= 0 && below < count) copy_tooltip(tabs_[static_cast<std::size_t>(below)].title.c_str());
      else copy_tooltip(below == count ? _("New tab") : nullptr);
      redraw();
      return 1;
    }
    case NTK_PUSH:
      pressed_ = tab;
      if (tab >= 0 && tab < count && Ntk::event_button() == NTK_LEFT_MOUSE && !over_cross(tab)) host_.choose(tab);
      return 1;
    case NTK_DRAG:
      if (pressed_ >= 0 && pressed_ < count && tab >= 0 && tab < count && tab != pressed_ && pressed_ == chosen_) {
        host_.move(pressed_, tab);
        pressed_ = tab;
      }
      return 1;
    case NTK_RELEASE:
      if (tab != pressed_ || tab < 0) return 1;
      if (tab == count) host_.add();
      else if ((Ntk::event_button() == NTK_MIDDLE_MOUSE && host_.middle_closes()) || over_cross(tab)) host_.close(tab);
      return 1;
    default: return N_Widget::handle(event);
  }
}

}  // namespace nde
