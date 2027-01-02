// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The workspaces on the start screen, small, with the windows on them. A click
// goes there, and Start stays open.
#pragma once

#include <NTK/N_Group.H>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

class N_Image;

namespace nde {

class Backdrop;

struct Desk {
  // Places are parts of the whole screen.
  struct Window {
    double x = 0, y = 0, w = 0, h = 0;
    N_Image *icon = nullptr;  // kept by find_icon()
    bool operator==(const Window &) const = default;
  };
  std::string name;
  bool current = false;
  std::vector<Window> windows;
  bool operator==(const Desk &) const = default;
};

class DeskStrip : public N_Group {
 public:
  static constexpr int kHigh = 52;

  DeskStrip(const Backdrop &behind, std::function<void(std::size_t)> chosen);

  bool set(std::vector<Desk> desks);  // whether that changed something
  int wanted_width(int most) const;   // 0 if there is nothing to choose
  void place(int x, int y, int w);

 private:
  class Key;
  int each() const;  // how wide one is

  const Backdrop &behind_;
  std::function<void(std::size_t)> chosen_;
  std::vector<Desk> desks_;
};

}  // namespace nde
