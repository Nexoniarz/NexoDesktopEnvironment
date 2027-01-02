// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window with what the user can choose about the file manager.
#pragma once

#include "options.hpp"
#include "options_window.hpp"

namespace nexo {

class Preferences : public nde::OptionsWindow {
 public:
  Preferences(Options &options, std::function<void()> changed);

 private:
  void fill_view();
  void fill_side();
  void fill_behaviour();
  void fill_more();
  void fill_shortcuts();

  Options &options_;
};

}  // namespace nexo
