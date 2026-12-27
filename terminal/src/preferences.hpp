// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The window with the user's choices; they are used as they are made.
#pragma once

#include <NTK/N_Double_Window.H>

#include <functional>

#include "options.hpp"

namespace nexo {

class Preferences : public N_Double_Window {
 public:
  Preferences(Options &options, std::function<void()> changed);

 private:
  void done();

  Options &options_;
  std::function<void()> changed_;
};

}  // namespace nexo
