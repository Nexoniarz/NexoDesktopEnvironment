// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The sets of colours to choose from.
#pragma once

#include <string>
#include <vector>

#include "vt/terminal.hpp"

namespace nexo {

struct ColourSet {
  const char *name;   // as in the configuration
  const char *title;  // to be translated
};

// "auto" first: light or dark, as the desktop is.
const std::vector<ColourSet> &colour_sets();
vt::Palette palette_of(const std::string &name, bool dark_desktop);

}  // namespace nexo
