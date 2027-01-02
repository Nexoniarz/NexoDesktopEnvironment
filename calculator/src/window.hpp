// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window of the calculator.
#pragma once

#include <NTK/N_Double_Window.H>

#include <array>

#include "pages.hpp"
#include "settings_client.hpp"

class N_Button;
class N_Segmented;

namespace nexo {

class CalculatorWindow : public N_Double_Window {
 public:
  CalculatorWindow();
  ~CalculatorWindow() override;

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 private:
  void read_options();
  void save_options() const;
  void place();
  void show_page(int index);

  Session session_;
  N_Segmented *choice_ = nullptr;
  N_Button *past_ = nullptr;
  CalculatorPage *calculator_ = nullptr;
  ProgrammerPage *programmer_ = nullptr;
  GraphPage *graph_ = nullptr;
  UnitsPage *units_ = nullptr;
  std::array<Page *, 4> pages_{};
  int page_ = 0;
  nde::SettingsClient settings_;  // for the look
};

// Whether numbers have a comma here.
bool locale_has_comma();

}  // namespace nexo
