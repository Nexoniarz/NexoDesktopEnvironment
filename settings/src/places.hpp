// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The list of pages at the left of the window: a card with a line for each.
#pragma once

#include <NTK/N_Group.H>

#include <functional>
#include <string>
#include <vector>

namespace nexo {

class Places : public N_Group {
 public:
  Places(int x, int y, int w, int h, std::function<void(int)> chosen);

  void add_place(const std::string &name, const std::vector<std::string> &icons);  // the first there is
  void choose(int place);
  int handle(int event) override;

 protected:
  void draw() override;

 private:
  void go(int place);

  std::function<void(int)> chosen_;
  int current_ = 0;
};

}  // namespace nexo
