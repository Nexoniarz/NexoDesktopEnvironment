// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The list of pages at the left of the window: a card with a line for each,
// under headings.
#pragma once

#include <NTK/N_Group.H>

#include <functional>
#include <string>
#include <vector>

class N_Box;
class N_Scroll;

namespace nexo {

class Place;

class Places : public N_Group {
 public:
  Places(int x, int y, int w, int h, std::function<void(int)> chosen);

  void add_place(const std::string &name, const std::vector<std::string> &icons);  // the first there is
  void add_heading(const std::string &text);
  void choose(int place);
  int handle(int event) override;
  void resize(int x, int y, int w, int h) override;

 protected:
  void draw() override;

 private:
  void go(int place);
  void fit_lines();

  std::function<void(int)> chosen_;
  N_Scroll *list_;
  std::vector<Place *> places_;
  std::vector<N_Box *> headings_;
  int below_ = 0;  // where the next line goes
  int current_ = 0;
};

}  // namespace nexo
