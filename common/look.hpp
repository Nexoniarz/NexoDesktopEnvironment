// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The look all programs of the desktop share: light or dark, the accent, how
// round things are.
#pragma once

#include <string>

class N_Window;

namespace nde {

// Names as in the settings; unknown ones change nothing. A theme asked for with
// NTK_RELIEF_THEME stays, so one program can be tried in another.
void use_look(const std::string &theme, const std::string &accent, const std::string &corners);

// How NTK draws keys and fields, and the icons; an empty name is the usual one.
void use_style(const std::string &scheme, const std::string &icons);

// How high a window without a title bar stands above what is behind it.
enum class Height { Flat = 0, Panel = 1, Window = 2 };

// Round corners for a window at the edges of the screen, by the compositor or
// else in whole pixels. After it is shown, and whenever its size changes.
void round_window(N_Window &window, int radius, Height height);

// Paints over the corners of what was drawn in this rectangle.
void round_off(int x, int y, int w, int h, int radius, unsigned colour);

}  // namespace nde
