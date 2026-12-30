// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// A list of places at the side of a window: a card with a line for each,
// under headings.
#pragma once

#include <NTK/N_Group.H>

#include <functional>
#include <string>
#include <utility>
#include <vector>

class N_Box;
class N_Scroll;

namespace nde {

class Place;

class SideList : public N_Group {
 public:
  SideList(int x, int y, int w, int h, std::function<void(int)> chosen);

  // A press with the right button on a place; coordinates of the window.
  void on_menu(std::function<void(int place, int x, int y)> menu) { menu_ = std::move(menu); }
  void add_place(const std::string &name, const std::vector<std::string> &icons);  // the first there is
  void icon_size(int size);
  void add_heading(const std::string &text);
  void choose(int place);  // -1 for none of them
  int wanted_width() const;  // for the longest name to fit in the font in use
  void clear_places();     // to fill it anew; not from its own callback
  int handle(int event) override;
  void resize(int x, int y, int w, int h) override;

 protected:
  void draw() override;

 private:
  void go(int place);
  int bar_width() const;
  void fit_lines();

  std::function<void(int)> chosen_;
  std::function<void(int, int, int)> menu_;
  N_Scroll *list_;
  std::vector<Place *> places_;
  std::vector<N_Box *> headings_;
  int below_ = 0;  // where the next line goes
  int current_ = 0;
  int icon_size_ = 18;
};

}  // namespace nde
