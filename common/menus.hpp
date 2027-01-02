// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Menus. NTK's items point to their texts and pictures,
// which have to live as long as the menu is open.
#pragma once

#include <NTK/N_Menu_Item.H>

#include <deque>
#include <functional>
#include <string>
#include <utility>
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
  // With this symbol, in the colour of the text.
  void add(const std::string &text, const char *symbol, Run run);
  void add_check(const std::string &text, bool on, Run run);
  void disable_last();
  void check_last(bool on);  // makes it one that is on or off
  void show_key(int shortcut);  // beside the last one: how NTK writes keys, as in N_Shortcut
  void divider();  // under the last one
  void begin(const std::string &text, N_Image *icon);  // a submenu
  void end();

  // Shows it above or below a bar of this height, until the user has chosen.
  void show(int x, int bar_height);
  // The same below or above a widget.
  void show_at(const N_Widget &at);
  void show_at(int x, int y, int w, int h);

  // For a menu bar that shows it, and what to do when something was chosen there.
  const N_Menu_Item *items();
  void run(const N_Menu_Item *chosen) const;

 private:
  N_Menu_Item &item(const std::string &text, N_Image *icon);

  std::vector<N_Menu_Item> items_;
  std::vector<Run> runs_;  // one for each item
  std::deque<std::string> texts_;        // deques: addresses stay the same
  std::deque<N_Multi_Label> labels_;
};

// All programs in menus, by the names of their categories.
std::vector<std::pair<std::string, std::vector<const App *>>> programs_by_category(
    const Apps &apps);

}  // namespace nde
