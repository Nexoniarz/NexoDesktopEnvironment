// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The user's choices, in ~/.config/nexo/terminal.conf.
#pragma once

#include <string>

#include "vt/terminal.hpp"

namespace nexo {

struct Options {
  std::string font = "monospace";
  int font_size = 11;            // points
  std::string colours = "auto";  // see colours.hpp
  int history = 10000;           // lines
  vt::CursorForm cursor = vt::CursorForm::Block;
  bool cursor_blinks = false;

  static constexpr int kSmallest = 5, kLargest = 72, kMostHistory = 1000000;

  void load();        // what is missing or wrong stays as it is
  bool save() const;
};

}  // namespace nexo
