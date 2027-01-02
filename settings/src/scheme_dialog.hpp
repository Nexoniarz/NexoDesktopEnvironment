// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window where the user makes a set of colours, with a small window that shows it.
#pragma once

#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>

#include <memory>
#include <optional>

#include "colour_schemes.hpp"

namespace nexo {

// A small window in that style: its bar, a field, a key and the main one. `accent`: instead of the theme's.
void draw_style(N_Theme &theme, Relief_Theme base, int x, int y, int w, int h, std::optional<unsigned> accent = std::nullopt);

std::shared_ptr<N_Theme> theme_of(const nde::ColourScheme &scheme);  // null if NTK can't use it
inline Relief_Theme base_of(const nde::ColourScheme &scheme) { return scheme.is_dark() ? RELIEF_DARK : RELIEF_LIGHT; }

// Nothing if the user doesn't want to.
std::optional<nde::ColourScheme> ask_scheme(const nde::ColourScheme &from);

}  // namespace nexo
