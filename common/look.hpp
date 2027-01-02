// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The look all programs of the desktop share: light or dark, the accent, how
// round things are.
#pragma once

#include <string>

#include "colour_schemes.hpp"

class N_Window;

namespace nde {

// The style without which nothing needs to be said about it: ReliefUI.
constexpr const char *kOwnStyle = "reliefui";

// Names as in the settings; unknown ones change nothing. A theme asked for with
// NTK_RELIEF_THEME or NTK_THEME stays, so one program can be tried in another.
struct Look {
  std::string theme, accent, corners;
  std::string style = kOwnStyle;  // the id of one of NTK's themes
  std::string font{}, fixed_font{};  // families; empty: those of the style
  bool clear_text = false;           // black or white, by the ground
};
void use_look(const Look &look);

// Which of the two settings for corners counts with this style.
inline bool has_our_shape(const std::string &style) { return style == kOwnStyle || style.empty() || is_scheme_id(style); }
inline std::string corners_for(const std::string &style, const std::string &ours, const std::string &others) {
  return has_our_shape(style) ? ours : others;
}

// The icons in programs of the desktop; an empty name is the usual theme.
void use_icons(const std::string &theme);

// How high a window without a title bar stands above what is behind it.
enum class Height { Flat = 0, Panel = 1, Window = 2 };

bool composited();  // whether windows can be see-through now

// Round corners for a window at the edges of the screen, by the compositor or
// else in whole pixels. After it is shown, and whenever its size changes.
void round_window(N_Window &window, int radius, Height height);

// How round something this high is in the style in use: as a pill where the style is round, and
// with the corners of its keys at most. For bars, marks and small cards that we draw ourselves.
double corner_of(double height);

// Paints over the corners of what was drawn in this rectangle.
void round_off(int x, int y, int w, int h, int radius, unsigned colour);

}  // namespace nde
