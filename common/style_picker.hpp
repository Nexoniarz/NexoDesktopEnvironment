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

class StylePicker : public N_Popover {
 public:
  // Changes them, and calls `changed` each time.
  StylePicker(Pattern &pattern, Hue &hue, std::function<void()> changed);

 private:
  Pattern &pattern_;
  Hue &hue_;
  std::function<void()> changed_;
};

}  // namespace nde
