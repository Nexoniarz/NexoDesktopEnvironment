// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The field to search the text with, over the top right corner of the terminal.
#pragma once

#include <NTK/N_Double_Window.H>

#include <functional>
#include <string>

class N_Input;

namespace nexo {

class SearchBar : public N_Double_Window {
 public:
  static constexpr int kWidth = 340, kHeight = 48;
  struct Host {
    // `anew`: from the end, and not from what was found before.
    std::function<bool(const std::string &text, bool backwards, bool anew)> find;
    std::function<void()> closed;
  };
  SearchBar(int x, int y, Host host);
  void open();
  void look(bool backwards, bool anew = false);
  int handle(int event) override;

 private:
  Host host_;
  N_Input *text_;
};

}  // namespace nexo
