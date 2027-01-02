// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The monitors: which are on, where they stand, their resolutions (RandR).
#pragma once

#include <cstdint>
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
  int scale = 100;  // percent: how large things are on it
  std::int32_t stretch = kNoStretch;  // see stretch_all()
  DisplayMode mode;
  std::vector<DisplayMode> modes;  // the monitor's favourite first
  bool operator==(const Display &) const = default;

  // As it stands on the desk, turned, and with the scale: how much of the screen it shows.
  int width() const { return stretched(turn % 180 ? mode.height : mode.width); }
  int height() const { return stretched(turn % 180 ? mode.width : mode.height); }

  static constexpr std::int32_t kNoStretch = 1 << 16;

 private:
  int stretched(int pixels) const {  // rounded as the X server does it
    return static_cast<int>((static_cast<std::int64_t>(pixels) * stretch + kNoStretch - 1) / kNoStretch);
  }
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

// X11 has one size for everything: programs draw for the monitor with the largest
// scale, and the server shows it smaller on the others. The stretch is how many
// pixels of the screen go into one of the monitor, in 65536ths.
void stretch_all(std::vector<Display> &displays);
int largest_scale(const std::vector<Display> &displays);  // of those that are on

// "DP-1=2560x1440@143912+0+0t0ps150;HDMI-1=off", to be kept in a file; without "s"
// the scale stays.
std::string displays_text(const std::vector<Display> &displays);
// Changes the displays to what the text says. False if it is about other
// monitors or says something wrong; then nothing is changed.
bool read_displays(std::string_view text, std::vector<Display> &displays);
// Moves this one to the nearest place where it touches another and covers none.
void attach(std::vector<Display> &displays, std::size_t moved);
// Moves them so that none is left of or above the corner of the screen.
void settle(std::vector<Display> &displays);

}  // namespace nde
