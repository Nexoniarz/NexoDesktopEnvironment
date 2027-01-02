// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "tools.hpp"

#include <NTK/N_Color_Chooser.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "i18n.hpp"

namespace nde {

namespace {

void draw_ground(const N_Button &key, bool chosen) {
  n_rectf(key.x(), key.y(), key.w(), key.h(), N_Relief::color(RELIEF_PLANE));
  const double radius = N_Relief::radius(RELIEF_RADIUS_KEY);
  if (chosen) N_Theme::fill_rounded(key.x(), key.y(), key.w(), key.h(), radius, N_Relief::color(RELIEF_CHOSEN));
}

void line(int x1, int y1, int x2, int y2) { n_line(x1, y1, x2, y2); }

void draw_tool(Tool tool, int x, int y, int side) {
  const int right = x + side, below = y + side, middle_x = x + side / 2;
  constexpr int kThin = 2, kThick = 6;
  n_line_style(NTK_SOLID | NTK_CAP_ROUND | NTK_JOIN_ROUND, tool == Tool::Marker ? kThick : kThin);
  switch (tool) {
    case Tool::Select:
      n_line_style(NTK_DASH, kThin);
      n_rect(x, y + 1, side, side - 2);
      break;
    case Tool::Pen:
      n_begin_line();
      n_curve(x, below - 3, x + side / 3.0, y - side / 2.0, middle_x + 1, below + side / 2.0, right, y + 3);
      n_end_line();
      break;
    case Tool::Marker: line(x + 3, below - 4, right - 3, y + 4); break;
    case Tool::Line: line(x + 1, below - 1, right - 1, y + 1); break;
    case Tool::Arrow:
      line(x + 1, below - 1, right - 1, y + 1);
      line(right - 1, y + 1, right - side / 2, y + 1);
      line(right - 1, y + 1, right - 1, y + side / 2);
      break;
    case Tool::Box: n_rect(x, y + 2, side, side - 4); break;
    case Tool::Ellipse: n_arc(x, y + 1, side, side - 2, 0, 360); break;
    case Tool::Text:
      line(x + 2, y + 2, right - 2, y + 2);
      line(middle_x, y + 2, middle_x, below - 1);
      break;
    case Tool::Number:
      n_arc(x, y, side, side, 0, 360);
      n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_CAPTION).size);
      n_draw("1", x, y, side, side, NTK_ALIGN_CENTER);
      break;
    case Tool::Pixels: {
      const int part = side / 3;
      for (int i = 0; i < 9; i += 2) n_rectf(x + i % 3 * part, y + i / 3 * part, part, part);
      break;
    }
    case Tool::Blur: {  // a drop
      n_begin_loop();
      n_curve(middle_x, y, middle_x + 1, y + side / 4.0, right - 2, y + side / 2.0, right - 2, below - side / 3.0);
      n_arc(middle_x, below - side / 3.0, side / 2.0 - 2, 0, -180);
      n_curve(x + 2, below - side / 3.0, x + 2, y + side / 2.0, middle_x - 1, y + side / 4.0, middle_x, y);
      n_end_loop();
      break;
    }
    case Tool::Pick:  // a pipette
      line(x + 1, below - 1, x + 4, below - 4);
      n_line_style(NTK_SOLID | NTK_CAP_ROUND, kThin + 2);
      line(x + 5, below - 5, right - 6, y + 6);
      n_line_style(NTK_SOLID | NTK_CAP_ROUND, kThin);
      line(right - 9, y + 4, right - 4, y + 9);
      n_line_style(NTK_SOLID | NTK_CAP_ROUND, kThick - 1);
      line(right - 5, y + 5, right - 3, y + 3);
      break;
  }
  n_line_style(0);
}

}  // namespace

const char *tool_name(Tool tool) {
  switch (tool) {
    case Tool::Select: return _("Choose a part, or move what was drawn");
    case Tool::Pen: return _("Pen");
    case Tool::Marker: return _("Marker");
    case Tool::Line: return _("Line");
    case Tool::Arrow: return _("Arrow");
    case Tool::Box: return _("Rectangle");
    case Tool::Ellipse: return _("Ellipse");
    case Tool::Text: return _("Text");
    case Tool::Number: return _("Numbers, one after the other");
    case Tool::Pixels: return _("Make a part unreadable");
    case Tool::Blur: return _("Blur a part");
    case Tool::Pick: return _("Take a colour from the picture");
  }
  return "";
}

char tool_key(Tool tool) {
  if (tool == Tool::Blur) return 'b';
  if (tool == Tool::Pick) return 'i';
  return static_cast<char>('0' + (static_cast<int>(tool) + 1) % kNumbered);
}

ToolKey::ToolKey(Tool tool, std::function<void()> press) : N_Button(0, 0, 10, 10), tool_(tool) {
  const char key = tool_key(tool);
  copy_tooltip((std::string(tool_name(tool)) + " (" + static_cast<char>(key >= 'a' ? key - 'a' + 'A' : key) + ")").c_str());
  visible_focus(0);
  on(std::move(press));
}

void ToolKey::choose(bool chosen) {
  value(chosen);
  redraw();
}

void ToolKey::draw() {
  constexpr int kSide = 18;
  draw_ground(*this, value() != 0);
  n_color(N_Relief::color(value() ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
  draw_tool(tool_, x() + (w() - kSide) / 2, y() + (h() - kSide) / 2, kSide);
}

ColourKey::ColourKey(std::uint32_t rgb, std::function<void()> press) : N_Button(0, 0, 10, 10), rgb_(rgb) {
  visible_focus(0);
  on(std::move(press));
}

void ColourKey::choose(bool chosen) {
  chosen_ = chosen;
  redraw();
}

void ColourKey::colour(std::uint32_t rgb) {
  rgb_ = rgb;
  any_ = false;
  redraw();
}

void ColourKey::any() {
  any_ = true;
  copy_tooltip(_("Another colour…"));
  redraw();
}

void ColourKey::draw() {
  draw_ground(*this, false);
  if (any_) {
    constexpr int kParts = 12, kWhole = 360;
    const int size = std::min(w(), h()) - 6, px = x() + (w() - size) / 2, py = y() + (h() - size) / 2;
    for (int i = 0; i < kParts; ++i) {  // all around the circle of colours
      double r = 0, g = 0, b = 0;
      N_Color_Chooser::hsv2rgb(6.0 * i / kParts, 0.8, 1, r, g, b);
      const auto byte = [](double part) { return static_cast<uchar>(std::lround(part * 255)); };
      n_color(n_rgb_color(byte(r), byte(g), byte(b)));
      n_pie(px, py, size, size, i * kWhole / kParts, (i + 1) * kWhole / kParts);
    }
    return;
  }
  const int side = std::min(w(), h()) - 4, left = x() + (w() - side) / 2, top = y() + (h() - side) / 2;
  const auto disc = [&](int gap, N_Color colour) {
    const int size = side - 2 * gap;
    N_Theme::fill_rounded(left + gap, top + gap, size, size, size / 2.0, colour);
  };
  constexpr int kEdge = 2;
  disc(0, N_Relief::color(chosen_ ? RELIEF_TEXT : RELIEF_LINE));
  if (chosen_) disc(kEdge, N_Relief::color(RELIEF_PLANE));
  // Not only shifted: black would be the number of a colour of the theme.
  disc(chosen_ ? 2 * kEdge : 1, n_rgb_color(static_cast<uchar>(rgb_ >> 16), static_cast<uchar>(rgb_ >> 8), static_cast<uchar>(rgb_)));
}

FillKey::FillKey(std::function<void(bool)> changed) : N_Button(0, 0, 10, 10) {
  copy_tooltip(_("Fill rectangles and ellipses"));
  visible_focus(0);
  on([this, changed = std::move(changed)] { changed(value() == 0); });
}

void FillKey::choose(bool chosen) {
  value(chosen);
  redraw();
}

void FillKey::draw() {
  constexpr int kWide = 14, kHigh = 12, kRound = 3;
  draw_ground(*this, value() != 0);
  const int left = x() + (w() - kWide) / 2, top = y() + (h() - kHigh) / 2;
  n_color(N_Relief::color(value() ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
  if (value()) n_rounded_rectf(left, top, kWide, kHigh, kRound);
  else n_rounded_rect(left, top, kWide, kHigh, kRound);
}

WidthKey::WidthKey(int width, std::function<void()> press) : N_Button(0, 0, 10, 10), width_(width) {
  copy_tooltip(_("How thick lines are, and how large letters are"));
  visible_focus(0);
  on(std::move(press));
}

void WidthKey::choose(bool chosen) {
  value(chosen);
  redraw();
}

void WidthKey::draw() {
  draw_ground(*this, value() != 0);
  const double side = width_ + 2;
  N_Theme::fill_rounded(x() + (w() - side) / 2, y() + (h() - side) / 2, side, side, side / 2, N_Relief::color(RELIEF_TEXT));
}

}  // namespace nde
