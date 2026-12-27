// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "look.hpp"

#include <NTK/N_Icon.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/shape.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string_view>
#include <utility>
#include <vector>

namespace nde {

namespace {

constexpr std::array<std::pair<std::string_view, Relief_Theme>, 3> kThemes{
    {{"light", RELIEF_LIGHT}, {"dark", RELIEF_DARK}, {"oled", RELIEF_OLED}}};
constexpr std::array<std::pair<std::string_view, Relief_Accent>, 6> kAccents{
    {{"mono", RELIEF_MONO}, {"blue", RELIEF_BLUE}, {"signal", RELIEF_SIGNAL},
     {"green", RELIEF_GREEN}, {"violet", RELIEF_VIOLET}, {"rose", RELIEF_ROSE}}};

struct Corners {
  std::string_view name;
  int small, key, plane;  // radii, as in NTK's themes
};
constexpr std::array<Corners, 3> kCorners{{{"square", 2, 3, 4}, {"soft", 5, 8, 12}, {"round", 8, 12, 18}}};

bool composited() {
  const std::string name = "_NET_WM_CM_S" + std::to_string(n_screen);
  return XGetSelectionOwner(n_display, XInternAtom(n_display, name.c_str(), False)) != None;
}

// Rows of whole pixels.
std::vector<XRectangle> rounded(int width, int height, int radius) {
  std::vector<XRectangle> out;
  const auto add = [&out](int x, int y, int w, int h) {
    out.push_back({static_cast<short>(x), static_cast<short>(y), static_cast<unsigned short>(w),
                   static_cast<unsigned short>(h)});
  };
  for (int row = 0; row < radius; ++row) {
    const double dy = radius - row - 0.5;
    const int inset = radius - static_cast<int>(std::lround(std::sqrt(radius * radius - dy * dy)));
    add(inset, row, width - 2 * inset, 1);
    add(inset, height - 1 - row, width - 2 * inset, 1);
  }
  add(0, radius, width, height - 2 * radius);
  return out;
}

}  // namespace

void use_look(const std::string &theme, const std::string &accent, const std::string &corners) {
  if (!std::getenv("NTK_RELIEF_THEME"))
    for (const auto &[name, value] : kThemes)
      if (name == theme && N_Relief::theme() != value) N_Relief::theme(value);
  static std::string accent_in_use, corners_in_use;
  if (accent != accent_in_use)
    for (const auto &[name, value] : kAccents)
      if (name == accent) {
        accent_in_use = accent;
        N_Relief::accent(value);
      }
  if (corners == corners_in_use) return;
  const auto it = std::ranges::find(kCorners, corners, &Corners::name);
  if (it == kCorners.end()) return;
  corners_in_use = corners;
  static N_Theme rounder("NDE");
  rounder.radius(RELIEF_RADIUS_SMALL, it->small);
  rounder.radius(RELIEF_RADIUS_KEY, it->key);
  rounder.radius(RELIEF_RADIUS_PLANE, it->plane);
  N_Theme::use(&rounder);
}

void use_style(const std::string &scheme, const std::string &icons) {
  static std::string scheme_in_use = "relief", icons_in_use;
  if (!std::getenv("NTK_ICON_THEME") && icons != icons_in_use) {
    icons_in_use = icons;
    N_Icon::theme(icons.empty() ? nullptr : icons.c_str());
    Ntk::redraw();
  }
  const bool other = !scheme.empty() && scheme != scheme_in_use;
  if (other) {
    scheme_in_use = scheme;
    Ntk::scheme(scheme.c_str());
  }
  if (scheme_in_use == "relief") return;
  // The older ways have light colours of their own; here they get those of the theme.
  using Set = void (*)(uchar, uchar, uchar);
  static std::array<N_Color, 4> colours_in_use{};
  const std::array<N_Color, 4> wanted{N_Relief::rgb(RELIEF_GROUND), N_Relief::rgb(RELIEF_WELL), N_Relief::rgb(RELIEF_TEXT),
                                      N_Relief::rgb(RELIEF_ACCENT)};
  if (!other && wanted == colours_in_use) return;
  colours_in_use = wanted;
  const std::array<Set, 3> set{Ntk::background, Ntk::background2, Ntk::foreground};
  for (std::size_t i = 0; i < set.size(); ++i) {
    uchar r = 0, g = 0, b = 0;
    Ntk::get_color(wanted.at(i), r, g, b);
    set.at(i)(r, g, b);
  }
  Ntk::set_color(NTK_SELECTION_COLOR, wanted[3]);
  Ntk::reload_scheme();  // some have a pattern, made of the colour of the ground
  Ntk::redraw();
}

void round_window(N_Window &window, int radius, Height height) {
  if (!window.shown()) return;
  // In real pixels: NTK's are larger on a scaled screen.
  const double scale = Ntk::screen_scale(window.screen_num());
  const auto pixels = [scale](int units) { return static_cast<int>(std::lround(units * scale)); };
  const int wide = pixels(window.w()), high = pixels(window.h());
  const int round = std::clamp(pixels(radius), 0, std::min(wide, high) / 2);
  const Window id = n_xid(&window);
  const std::array<long, 2> look{round, static_cast<long>(height)};  // Xlib wants longs for 32 bits
  XChangeProperty(n_display, id, XInternAtom(n_display, "_NEXO_LOOK", False), XA_CARDINAL, 32,
                  PropModeReplace, reinterpret_cast<const unsigned char *>(look.data()),
                  static_cast<int>(look.size()));
  if (round == 0 || composited()) {
    XShapeCombineMask(n_display, id, ShapeBounding, 0, 0, None, ShapeSet);
    return;
  }
  std::vector<XRectangle> rects = rounded(wide, high, round);
  XShapeCombineRectangles(n_display, id, ShapeBounding, 0, 0, rects.data(), static_cast<int>(rects.size()),
                          ShapeSet, Unsorted);
}

void round_off(int x, int y, int w, int h, int radius, unsigned colour) {
  const double r = std::min({radius, w / 2, h / 2});
  n_color(colour);
  for (const int right : {0, 1})
    for (const int below : {0, 1}) {
      // NTK's paths count from the middle of a pixel, and we from its edge.
      constexpr double kHalf = 0.5;
      const double corner_x = (right ? x + w : x) - kHalf, corner_y = (below ? y + h : y) - kHalf;
      const double to_x = right ? -1 : 1, to_y = below ? -1 : 1;
      constexpr int kSteps = 12;
      n_begin_complex_polygon();
      // One pixel over the edges, or a line of what was there is left.
      n_vertex(corner_x - to_x, corner_y - to_y);
      n_vertex(corner_x - to_x, corner_y + to_y * r);
      for (int i = 0; i <= kSteps; ++i) {
        const double angle = std::numbers::pi / 2 * i / kSteps;
        n_vertex(corner_x + to_x * r * (1 - std::cos(angle)), corner_y + to_y * r * (1 - std::sin(angle)));
      }
      n_vertex(corner_x + to_x * r, corner_y - to_y);
      n_end_complex_polygon();
    }
}

}  // namespace nde
