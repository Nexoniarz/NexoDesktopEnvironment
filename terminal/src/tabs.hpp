// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The row of tabs above the terminal; there when there is more than one.
#pragma once

#include <NTK/N_Widget.H>

#include <functional>
#include <string>
#include <vector>

namespace nexo {

class Tabs : public N_Widget {
 public:
  struct Tab {
    std::string title;
    bool wants_look = false;
  };
  struct Host {
    std::function<void(int)> choose, close;
    std::function<void(int from, int to)> move;
    std::function<void()> add;
    std::function<bool()> middle_closes;  // the middle button closes a tab
  };
  Tabs(int x, int y, int w, int h, Host host);
  void show_tabs(std::vector<Tab> tabs, int chosen);

  void draw() override;
  int handle(int event) override;

 private:
  int tab_width() const;
  int tab_at(int x) const;       // -1: none; the number of them: the "+"
  bool over_cross(int tab) const;

  Host host_;
  std::vector<Tab> tabs_;
  int chosen_ = 0, below_ = -1, pressed_ = -1;
};

}  // namespace nexo
