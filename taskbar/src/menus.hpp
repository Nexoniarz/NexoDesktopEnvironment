// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The menus of the taskbar. NTK's items point to their texts and pictures,
// which have to live as long as the menu is open.
#pragma once

#include <NTK/N_Menu_Item.H>

#include <deque>
#include <functional>
#include <string>
#include <vector>

class N_Widget;

namespace nde {

class Apps;
struct App;

constexpr int kMenuIcon = 20;

class Menu {
 public:
  using Run = std::function<void()>;

  void add(const std::string &text, Run run, N_Image *icon = nullptr);
  void divider();  // under the last one
  void begin(const std::string &text, N_Image *icon);  // a submenu
  void end();

  // Shows it above the bar `at` is on, until the user has chosen.
  void show(const N_Widget &at);

 private:
  N_Menu_Item &item(const std::string &text, N_Image *icon);

  std::vector<N_Menu_Item> items_;
  std::vector<Run> runs_;  // one for each item
  std::deque<std::string> texts_;        // deques: addresses stay the same
  std::deque<N_Multi_Label> labels_;
};

// All programs by category.
void add_programs(Menu &menu, const Apps &apps, const std::function<void(const App &)> &run);

}  // namespace nde
