// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "gtk_shape.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace nde {

namespace {

constexpr int kRoundestCheck = 4;  // more would make a circle of it, which means "one of these"

unsigned rgb_of(N_Color colour) { return static_cast<unsigned>(colour) >> 8; }

int radius_of(N_Part part, Relief_Radius usual) {
  const N_Part_Style &style = N_Theme::current().style(part);
  return style.drawing == N_Part_Style::BEVEL ? 0 : style.drawing != N_Part_Style::RELIEF && style.radius >= 0 ? style.radius : N_Relief::radius(usual);
}

}  // namespace

unsigned mixed(unsigned a, unsigned b, double part) {
  unsigned out = 0;
  for (int shift : {16, 8, 0}) {
    const double x = (a >> shift) & 0xFFU, y = (b >> shift) & 0xFFU;
    out |= static_cast<unsigned>(std::lround(x + (y - x) * part)) << shift;
  }
  return out;
}

Roles roles_in_use() {
  Roles out{};
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = rgb_of(N_Relief::rgb(static_cast<Relief_Role>(i)));
  return out;
}

GtkShape gtk_shape(N_Part part) {
  constexpr double kEdge = 0.2;  // of the way from the ground to the text
  const Roles roles = roles_in_use();
  const bool key = part == N_PART_KEY;
  const N_Color face = N_Relief::rgb(key ? RELIEF_KEY : RELIEF_WELL);
  const unsigned line = mixed(roles[RELIEF_GROUND], roles[RELIEF_TEXT], kEdge);
  GtkShape out{.face = rgb_of(face),
               .hover = key ? roles[RELIEF_KEY_HOVER] : rgb_of(face),
               .press = mixed(rgb_of(face), roles[RELIEF_TEXT], kEdge),
               .edge = line,
               .focus = roles[RELIEF_ACCENT],
               .radius = radius_of(part, RELIEF_RADIUS_KEY),
               .width = 1,
               .focus_width = 2,
               .bevel = false};
  const N_Part_Style &style = N_Theme::current().style(part);
  if (style.drawing == N_Part_Style::RELIEF) return out;
  const N_Color rest = style.normal.fill.over(face);
  out.face = rgb_of(rest);
  out.bevel = style.drawing == N_Part_Style::BEVEL;
  out.hover = out.bevel ? out.face : rgb_of(style.hover.fill.over(rest));
  out.press = out.bevel ? out.face : rgb_of(style.press.fill.over(rest));
  out.edge = rgb_of(style.normal.edge_color.over(rest));
  out.width = std::max(style.normal.edge, 0);
  // Some have only a line along the bottom, which these can't have beside round corners.
  if (out.width == 0 && style.normal.bottom > 0) {
    out.width = 1;
    out.edge = rgb_of(style.normal.bottom_color.over(rest));
  }
  return out;
}

int check_radius() { return std::min(radius_of(N_PART_CHECK, RELIEF_RADIUS_SMALL), kRoundestCheck); }
int popup_radius() { return radius_of(N_PART_POPUP, RELIEF_RADIUS_PLANE); }

}  // namespace nde
