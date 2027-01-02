// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the window manager draws itself, in ReliefUI: keys stand up, planes
// are flat, colour appears only where it means something.
#pragma once

#include <cairo.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "config.hpp"
#include "geometry.hpp"

namespace nexowm {

enum class Button { None, Minimize, Maximize, Close };

struct Style {
  struct Palette {
    std::uint32_t plane, line, line_active, hover;
    std::uint32_t key, key_edge, key_lip, key_highlight;
    std::uint32_t text, text_muted, accent, accent_on, led_off, warning, danger, danger_lip;
  };

  Palette colors{};
  std::string font;
  double scale = 1.0;
  int title_height = 0;
  int button = 0;      // side of a title bar button
  int radius = 0;
  int key_radius = 0;
  KeyDrawing key_drawing = KeyDrawing::Relief;
  int border = 0;
  int grab_width = 0;  // how far outside the frame its edges can be grabbed
  int icon = 0;        // side of a program's picture
  int corner = 0;      // how far along an edge a corner reaches
  int row = 0;         // a line in the window switcher

  int px(double units) const;
};

Style make_style(const Config &config, double scale);

struct SurfaceDeleter {
  void operator()(cairo_surface_t *p) const noexcept { cairo_surface_destroy(p); }
};
// A program's picture in the size that is drawn; nullptr if it has none.
using Icon = std::shared_ptr<cairo_surface_t>;
Icon make_icon(int w, int h, const std::vector<std::uint32_t> &argb, int side);

struct FrameLook {
  int width = 0;
  int height = 0;
  std::string title;
  std::string sandbox;  // the namespace the program is confined to, or empty
  Icon icon;
  bool active = false;
  bool urgent = false;
  bool rounded = true;
  bool maximized = false;
  bool can_minimize = true;
  bool can_maximize = true;
  Button hover = Button::None;
  Button pressed = Button::None;
};

struct ButtonPlace {
  Button button;
  Rect rect;
};

std::vector<ButtonPlace> button_places(const Style &style, const FrameLook &look);
Button button_at(const Style &style, const FrameLook &look, int x, int y);

// The title bar and the thin lines around the rest are drawn separately: a
// client can make its window huge, and only the title bar needs a buffer.
// Of the line around a window.
std::uint32_t edge_colour(const Style &style, const FrameLook &look);
void draw_title_bar(cairo_t *cr, const Style &style, const FrameLook &look);
void draw_edges(cairo_t *cr, const Style &style, const FrameLook &look);

struct SwitcherRow {
  std::string title;
  std::string sandbox;
  bool minimized = false;
  Icon icon;
};
Size switcher_size(const Style &style, std::size_t rows);
void draw_switcher(cairo_t *cr, const Style &style, const std::vector<SwitcherRow> &rows,
                   std::size_t selected);

struct MenuEntry {
  std::string label;
  std::string action;  // as in the settings of the keys
  std::string keys{};  // that do the same
  bool checked = false;
  bool enabled = true;
  bool gap = false;    // a line above it
};
Size menu_size(cairo_t *cr, const Style &style, const std::vector<MenuEntry> &entries);
// The one at this height that can be used.
std::optional<std::size_t> menu_entry_at(const Style &style, const std::vector<MenuEntry> &entries, int y);
void draw_menu(cairo_t *cr, const Style &style, Size size, const std::vector<MenuEntry> &entries,
               std::optional<std::size_t> selected);

Size notice_size(cairo_t *cr, const Style &style, const std::string &title,
                 const std::string &body);
void draw_notice(cairo_t *cr, const Style &style, Size size, const std::string &title,
                 const std::string &body);

// Rectangles that cover a w x h area with round corners (for SHAPE): all four,
// or only the top ones.
enum class Corners { All, Top };
std::vector<Rect> rounded(int w, int h, int radius, Corners corners);

// The line around such an area, in the lower left or right corner alone.
std::vector<Rect> corner_line(int radius, int width, bool right);

}  // namespace nexowm
