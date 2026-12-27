// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The window with the user's choices; they are used as they are made.
#pragma once

#include <NTK/N_Double_Window.H>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "options.hpp"

class N_Scroll;
class N_Segmented;

namespace nexo {

class Preferences : public N_Double_Window {
 public:
  Preferences(Options &options, std::function<void()> changed);

 private:
  void fill();  // the page that is chosen
  void refill();  // the same page, where it was
  void fill_general();
  void fill_look();
  void fill_colours();
  void fill_behaviour();
  void fill_programs();
  void fill_shortcuts();

  // Rows of a page, each below the last.
  void add_heading(const char *text);
  void add_name(const char *text, int width);
  void add_switch(const char *text, bool &value);
  void add_menu(const char *text, const std::vector<std::string> &names, int current, std::function<void(int)> chosen);
  template <typename Kind>
  void add_menu(const char *text, const std::vector<std::string> &names, Kind &value) {
    add_menu(text, names, static_cast<int>(value), [&value](int i) { value = static_cast<Kind>(i); });
  }
  void add_number(const char *text, int least, int most, int step, int &value);
  void add_percent(const char *text, int least, int most, int &value);
  void add_line(const char *text, const char *tip, const std::string &value, std::function<void(std::string)> changed);
  struct OwnColour {
    std::uint32_t now;  // of the set that is used
    std::uint32_t *own;
  };
  void add_colours(const char *text, const std::vector<OwnColour> &colours);
  void add_optional(const char *text, std::optional<std::uint32_t> &value, std::uint32_t otherwise);
  void add_shortcut(Action action, const char *title);

  Options &options_;
  std::function<void()> changed_;
  N_Segmented *pages_;
  N_Scroll *page_ = nullptr;
  int y_ = 0;
};

}  // namespace nexo
