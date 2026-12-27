// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The little window where a background gets its pattern and colour.
#pragma once

#include <NTK/N_Popover.H>

#include <functional>
#include <string>

#include "colours.hpp"

namespace nde {

std::string hue_label(Hue hue);  // for people, in their language

// The patterns and colours to choose from, in the current group. They change
// the two and call `changed` each time; both have to outlive the group.
constexpr int kStyleWidth = 440, kStyleHeight = 264;
void add_style_choices(int x, int y, Pattern &pattern, Hue &hue, const std::function<void()> &changed);

class StylePicker : public N_Popover {
 public:
  StylePicker(Pattern &pattern, Hue &hue, std::function<void()> changed);
};

}  // namespace nde
