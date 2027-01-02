// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "area.hpp"

#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <X11/Xlib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <string>
#include <thread>

#include "i18n.hpp"
#include "look.hpp"

namespace nde {

namespace {

constexpr int kLeast = 3;  // smaller is a click that has slipped

}  // namespace

AreaWindow::AreaWindow(const Shot &shot) : N_Double_Window(0, 0, 1, 1), shot_(shot), dark_(shot.rgb) {
  end();
  border(0);
  set_override();
  const float scale = Ntk::screen_scale(0);  // NTK's units are larger than pixels
  size(static_cast<int>(std::ceil(static_cast<float>(shot.w) / scale)), static_cast<int>(std::ceil(static_cast<float>(shot.h) / scale)));
  for (unsigned char &part : dark_) part = static_cast<unsigned char>(part * 2 / 5);
  constexpr int kDepth = 3;
  bright_picture_ = std::make_unique<N_RGB_Image>(shot_.rgb.data(), shot.w, shot.h, kDepth);
  dark_picture_ = std::make_unique<N_RGB_Image>(dark_.data(), shot.w, shot.h, kDepth);
  for (const auto &picture : {bright_picture_.get(), dark_picture_.get()}) picture->scale(w(), h(), 0, 1);
  cursor(NTK_CURSOR_CROSS);
}

Area AreaWindow::chosen() const {
  return {std::min(from_x_, to_x_), std::min(from_y_, to_y_), std::abs(to_x_ - from_x_), std::abs(to_y_ - from_y_)};
}

bool AreaWindow::grab() {
  // The key that has started us may still be down, and the window manager has the keyboard until it isn't.
  constexpr int kTries = 100;
  constexpr auto kPause = std::chrono::milliseconds(20);
  const auto window = n_xid(this);
  constexpr unsigned kEvents = ButtonPressMask | ButtonReleaseMask | PointerMotionMask;
  for (int i = 0; i < kTries; ++i) {
    if (XGrabKeyboard(n_display, window, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess &&
        XGrabPointer(n_display, window, False, kEvents, GrabModeAsync, GrabModeAsync, None, None, CurrentTime) == GrabSuccess)
      return true;
    std::this_thread::sleep_for(kPause);
  }
  return false;
}

std::optional<Area> AreaWindow::choose() {
  show();
  wait_for_expose();
  if (!grab()) {
    hide();
    return std::nullopt;
  }
  while (!done_ && shown()) Ntk::wait();
  XUngrabKeyboard(n_display, CurrentTime);
  XUngrabPointer(n_display, CurrentTime);
  hide();
  XSync(n_display, False);
  if (all_) return Area{0, 0, shot_.w, shot_.h};
  if (!taken_) return std::nullopt;
  const Area area = chosen();
  const float scale = Ntk::screen_scale(0);
  const auto pixels = [scale](int units) { return static_cast<int>(std::lround(static_cast<float>(units) * scale)); };
  return Area{pixels(area.x), pixels(area.y), pixels(area.w), pixels(area.h)};
}

void AreaWindow::draw() {
  dark_picture_->draw(0, 0);
  const Area area = chosen();
  n_font(NTK_HELVETICA, NTK_NORMAL_SIZE);
  constexpr int kPad = 12, kHigh = 32;
  const auto label = [](const std::string &text, int middle, int top, int most) {
    const int wide = static_cast<int>(n_width(text.c_str())) + 2 * kPad;
    const int left = std::clamp(middle - wide / 2, 0, std::max(most - wide, 0));
    N_Theme::fill_rounded(left, top, wide, kHigh, nde::corner_of(kHigh), N_Relief::color(RELIEF_PLANE));
    n_color(N_Relief::color(RELIEF_TEXT));
    n_draw(text.c_str(), left, top, wide, kHigh, NTK_ALIGN_CENTER);
  };
  if (!dragging_) return label(_("Draw over the part you want. Enter takes the whole screen, Escape nothing."), w() / 2, 2 * kPad, w());
  n_push_clip(area.x, area.y, area.w, area.h);
  bright_picture_->draw(0, 0);
  n_pop_clip();
  n_color(N_Relief::color(RELIEF_ACCENT));
  n_rect(area.x - 1, area.y - 1, area.w + 2, area.h + 2);
  const float scale = Ntk::screen_scale(0);
  const std::string size = std::to_string(std::lround(static_cast<float>(area.w) * scale)) + " × " +
                           std::to_string(std::lround(static_cast<float>(area.h) * scale));
  const bool room = area.y + area.h + kPad + kHigh <= h();
  label(size, area.x + area.w / 2, room ? area.y + area.h + kPad : std::max(area.y - kPad - kHigh, 0), w());
}

int AreaWindow::handle(int event) {
  switch (event) {
    case NTK_PUSH:
      if (Ntk::event_button() != NTK_LEFT_MOUSE) {
        done_ = true;
        return 1;
      }
      from_x_ = to_x_ = Ntk::event_x();
      from_y_ = to_y_ = Ntk::event_y();
      dragging_ = true;
      redraw();
      return 1;
    case NTK_DRAG:
      to_x_ = std::clamp(Ntk::event_x(), 0, w());
      to_y_ = std::clamp(Ntk::event_y(), 0, h());
      redraw();
      return 1;
    case NTK_RELEASE:
      if (!dragging_) return 1;
      dragging_ = false;
      if (chosen().w >= kLeast && chosen().h >= kLeast) taken_ = done_ = true;
      redraw();
      return 1;
    case NTK_KEYBOARD:
    case NTK_SHORTCUT:
      if (Ntk::event_key() == NTK_Escape) done_ = true;
      if (Ntk::event_key() == NTK_Enter || Ntk::event_key() == NTK_KP_Enter) done_ = all_ = true;
      return 1;
    case NTK_FOCUS:
    case NTK_ENTER:
    case NTK_MOVE: return 1;
    default: return N_Double_Window::handle(event);
  }
}

}  // namespace nde
