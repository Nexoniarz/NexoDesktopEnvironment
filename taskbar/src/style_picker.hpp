// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The little window where the start screen gets its pattern and colour.
#pragma once

#include <NTK/N_Popover.H>

#include <functional>
#include <string>

#include "settings.hpp"

namespace nde {

std::string hue_label(Hue hue);  // for people, in their language

class StylePicker : public N_Popover {
 public:
  // Changes the settings, and calls `changed` each time.
  StylePicker(StartSettings &settings, std::function<void()> changed);

 private:
  StartSettings &settings_;
  std::function<void()> changed_;
};

}  // namespace nde
