// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A window with the user's choices on pages, each used as it is made. Programs
// derive theirs from it and put rows on the pages.
#pragma once

#include <NTK/N_Double_Window.H>

#include <functional>
#include <string>
#include <vector>

#include "shortcuts.hpp"

class N_Scroll;
class N_Segmented;

namespace nde {

class OptionsWindow : public N_Double_Window {
 protected:
  struct Page {
    std::string name;
    std::function<void()> fill;  // adds its rows
  };
  static constexpr int kWidth = 720, kHeight = 620, kGap = 10, kEdge = 20, kKey = 34, kLine = 22;
  static constexpr int kRoom = kWidth - 2 * kEdge - 16;  // beside the bar to scroll with
  static constexpr int kField = 300;                     // of the part to choose something in

  // `name` is the one of the program, for the window manager.
  OptionsWindow(const char *title, const char *name, std::function<void()> changed);
  void show_pages(std::vector<Page> pages);  // at the end of the constructor
  void refill();                             // the same page, where it was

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
  // `take` gets the keys this row is to have.
  void add_shortcut(const char *title, const std::vector<Shortcut> &keys, const std::vector<Shortcut> &first,
                    std::function<void(const std::vector<Shortcut> &)> take);
  void add_button(const char *text, std::function<void()> pressed);

  bool lone_keys_ = false;  // shortcuts may be Delete or BackSpace alone
  std::function<void()> changed_;
  N_Scroll *page_ = nullptr;
  int y_ = 0;  // where the next row goes

 private:
  void fill();  // the page that is chosen

  N_Segmented *tabs_;
  std::vector<Page> pages_;
};

}  // namespace nde
