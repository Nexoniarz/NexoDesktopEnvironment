// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the style in use makes of the parts that GTK has as well.
#pragma once

#include <NTK/N_Theme.H>

#include <array>

namespace nde {

using Roles = std::array<unsigned, RELIEF_ROLE_COUNT>;  // the colours of the look, 0xRRGGBB
Roles roles_in_use();

struct GtkShape {
  unsigned face, hover, press, edge, focus;  // 0xRRGGBB
  int radius;                                // N_Part_Style::PILL: as round as can be
  int width, focus_width;                    // of the edge
  bool bevel;                                // light and shade instead of an edge
};
// N_PART_KEY or N_PART_WELL.
GtkShape gtk_shape(N_Part part);

int check_radius();
int popup_radius();

// `part` of the way from a to b.
unsigned mixed(unsigned a, unsigned b, double part);

}  // namespace nde
