// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The bar's place at the edge of the screen, and how it slides out of sight
// when a window needs the room or always.
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

#include "bar.hpp"
#include "look.hpp"
#include "tray.hpp"

namespace nde {

namespace {
constexpr double kFrame = 1.0 / 60;
constexpr double kWatch = 0.1;   // seconds between looks at the pointer while it can hide
constexpr int kLinger = 5;       // so many looks it stays after the pointer has left
constexpr double kSettle = 0.3;  // until a window that moves or closes has done so
}  // namespace

Rect Bar::screen_rect() const {
  Rect r;
  Ntk::screen_xywh(r.x, r.y, r.w, r.h, 0);
  return r;
}

Rect Bar::work_area() const {
  Rect r;
  Ntk::screen_work_area(r.x, r.y, r.w, r.h, 0);
  return r;
}

void Bar::take_place() {
  static constexpr int kEdges[] = {EDGE_BOTTOM | EDGE_LEFT | EDGE_RIGHT, EDGE_TOP | EDGE_LEFT | EDGE_RIGHT,
                                   EDGE_LEFT | EDGE_TOP | EDGE_BOTTOM, EDGE_RIGHT | EDGE_TOP | EDGE_BOTTOM};
  const int edges = kEdges[static_cast<std::size_t>(place_.edge)];
  if (edges != this->edges()) {
    // Small in between, or it would cover the whole screen for a moment.
    size(place_.thickness(), place_.thickness());
    this->edges(edges);
  }
  const Rect r = place_.rect(screen_rect());
  resize(r.x, r.y, r.w, r.h);
  const int near = place_.gap(), side = place_.side_gap();
  std::array<int, 4> gaps{side, side, side, side};  // left, top, right, bottom
  gaps[place_.edge == Side::Left ? 0U : place_.edge == Side::Top ? 1U : place_.edge == Side::Right ? 2U : 3U] = near;
  // Not the one opposite: the room there belongs to the windows.
  gaps[place_.edge == Side::Left ? 2U : place_.edge == Side::Top ? 3U : place_.edge == Side::Right ? 0U : 1U] = 0;
  if (gaps != std::array{gap_left(), gap_top(), gap_right(), gap_bottom()}) gap(gaps[0], gaps[1], gaps[2], gaps[3]);
  // A bar that can hide keeps no room free, and doesn't move for others that do.
  const int free = hiding_ == Hiding::Off ? place_.thickness() : -1;
  if (reserve() != free) reserve(free);
}

void Bar::take_shape() {
  const bool round = place_.floating && !place_.is_hidden();
  round_window(*this, round ? N_Relief::radius(RELIEF_RADIUS_PLANE) : 0, round ? Height::Panel : Height::Flat);
}

bool Bar::pointer_is_here() const {
  int px = 0, py = 0;
  Ntk::get_mouse(px, py);
  return place_.whole(screen_rect()).contains(px, py);
}

bool Bar::is_open_beside() const {
  if (menu_open_ || tray_->menu_open() || Ntk::pushed()) return true;
  if ((previews_ && previews_->shown()) || (quick_ && quick_->shown()) || (calendar_ && calendar_->shown()) || (weather_view_ && weather_view_->shown()) ||
      (music_view_ && music_view_->shown()))
    return true;
  return false;
}

bool Bar::is_used() const { return is_open_beside() || pointer_is_here(); }

void Bar::stay_over_start() {
  tasks_.in_front(static_cast<xcb_window_t>(n_xid(this)), true);
  Ntk::remove_timeout(on_over_start, this);
  Ntk::add_timeout(kWatch, on_over_start, this);
}

void Bar::on_over_start(void *data) {
  auto *self = static_cast<Bar *>(data);
  if (self->start_screen_->shown() && self->is_used()) Ntk::repeat_timeout(kWatch, on_over_start, data);
  else self->tasks_.in_front(static_cast<xcb_window_t>(n_xid(self)), false);
}

bool Bar::has_to_stay() const {
  if (hiding_ == Hiding::Off || (hiding_ == Hiding::Smart && !covered_)) return true;
  if (is_open_beside()) return true;
  if (std::ranges::any_of(buttons_, &TaskButton::attention)) return true;
  return !place_.is_hidden() && pointer_is_here();
}

// Looks whether to come or to go. While it could go, it looks again and again.
void Bar::watch() {
  Ntk::remove_timeout(on_watch, this);
  if (has_to_stay()) {
    lingers_ = kLinger;
    slide_to(0);
  } else if (lingers_ > 0) {
    --lingers_;
  } else {
    slide_to(place_.hidden());
  }
  const bool can_go = hiding_ == Hiding::Full || (hiding_ == Hiding::Smart && covered_);
  if (can_go && goal_ == 0) Ntk::add_timeout(kWatch, on_watch, this);
}

// The pointer has found the strip that is left, or something opens on the bar.
void Bar::come() {
  if (hiding_ == Hiding::Off || (goal_ == 0 && place_.out == 0)) return;
  lingers_ = kLinger;
  slide_to(0);
  Ntk::remove_timeout(on_watch, this);
  Ntk::add_timeout(kWatch, on_watch, this);
}

void Bar::slide_to(int goal) {
  if (goal == goal_ && goal == place_.out) return;
  goal_ = goal;
  Ntk::remove_timeout(on_slide, this);
  if (N_Relief::reduced_motion() || !shown()) {
    place_.out = goal;
    take_place();
    return;
  }
  Ntk::add_timeout(kFrame, on_slide, this);
}

void Bar::on_slide(void *data) {
  auto *self = static_cast<Bar *>(data);
  constexpr double kPart = 0.35;  // of the way that is left in each frame
  const int left = self->goal_ - self->place_.out;
  if (left == 0) return;
  const int step = static_cast<int>(std::ceil(std::abs(left) * kPart));
  self->place_.out += left > 0 ? step : -step;
  self->take_place();
  if (self->place_.out != self->goal_) Ntk::repeat_timeout(kFrame, on_slide, data);
}

void Bar::on_watch(void *self) { static_cast<Bar *>(self)->watch(); }

// Whether a window is where the bar is when it is shown.
void Bar::look_for_windows() {
  Ntk::remove_timeout(on_settled, this);
  if (hiding_ == Hiding::Smart) {
    const Rect bar = place_.whole(screen_rect());
    const double scale = Ntk::screen_scale(screen_num());
    const auto pixels = [scale](int v) { return static_cast<int>(std::lround(v * scale)); };
    covered_ = tasks_.any_within({pixels(bar.x), pixels(bar.y), pixels(bar.w), pixels(bar.h)});
  }
  watch();
}

void Bar::windows_moved() {
  if (hiding_ == Hiding::Off) return;
  look_for_windows();
  if (hiding_ == Hiding::Smart) Ntk::add_timeout(kSettle, on_settled, this);
}

void Bar::on_settled(void *self) { static_cast<Bar *>(self)->look_for_windows(); }

void Bar::set_hiding(Hiding hiding) {
  if (hiding == hiding_) return;
  hiding_ = hiding;
  covered_ = false;
  tasks_.follow_places(hiding == Hiding::Smart);
  take_place();
  windows_moved();
  watch();
}

}  // namespace nde
