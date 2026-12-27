// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The monitors: which are on, where they stand, their resolutions (RandR).
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "x11.hpp"

namespace nde {

struct DisplayMode {
  std::uint32_t id = 0;  // the server's
  int width = 0, height = 0;
  int millihertz = 0;
  bool operator==(const DisplayMode &) const = default;
};

struct Display {
  std::string name;  // the output's, such as "DP-1"
  bool on = false, primary = false;
  int x = 0, y = 0;
  int turn = 0;  // degrees to the left: 0, 90, 180, 270
  DisplayMode mode;
  std::vector<DisplayMode> modes;  // the monitor's favourite first
  bool operator==(const Display &) const = default;

  // As it stands on the desk, turned.
  int width() const { return turn % 180 ? mode.height : mode.width; }
  int height() const { return turn % 180 ? mode.width : mode.height; }
};

class Displays {
 public:
  Displays();

  bool ok() const { return usable_; }
  std::vector<Display> read() const;  // those with a monitor
  // False if the server didn't take it; then things are as before.
  bool apply(std::vector<Display> wanted) const;

 private:
  bool configure(const std::vector<Display> &wanted) const;

  X11 x_;
  bool usable_ = false;
};

// "DP-1=2560x1440@143912+0+0t0p;HDMI-1=off", to be kept in a file.
std::string displays_text(const std::vector<Display> &displays);
// Changes the displays to what the text says. False if it is about other
// monitors or says something wrong; then nothing is changed.
bool read_displays(std::string_view text, std::vector<Display> &displays);
// Moves this one to the nearest place where it touches another and covers none.
void attach(std::vector<Display> &displays, std::size_t moved);
// Moves them so that none is left of or above the corner of the screen.
void settle(std::vector<Display> &displays);

}  // namespace nde
