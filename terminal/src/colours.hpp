// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The sets of colours to choose from.
#pragma once

#include <string>
#include <vector>

#include "options.hpp"
#include "vt/terminal.hpp"

namespace nexo {

struct ColourSet {
  const char *name;   // as in the configuration
  const char *title;  // to be translated
};

// "auto" first: light or dark, as the desktop is. "own" last: what the user made.
const std::vector<ColourSet> &colour_sets();
vt::Palette palette_of(const Options &options, bool dark_desktop);
// Makes what is seen now the user's own set, to be changed.
void make_own(Options &options, bool dark_desktop);

}  // namespace nexo
