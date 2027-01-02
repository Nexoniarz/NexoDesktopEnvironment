// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The light of the monitors, with their gamma ramps (RandR): warmer in the
// evening, and calibrated by their colour profiles, which programs are told about.
#pragma once

#include <xcb/randr.h>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "x11.hpp"

namespace nde {

class ScreenColours {
 public:
  ScreenColours();
  ~ScreenColours();  // the light is as before again
  ScreenColours(const ScreenColours &) = delete;
  ScreenColours &operator=(const ScreenColours &) = delete;

  struct Wanted {
    bool warm = false;
    std::uint32_t kelvin = 0;
    std::map<std::string, std::string> profiles;  // files, by the names of the monitors
  };

  bool ok() const { return usable_; }
  void show(const Wanted &wanted);

 private:
  using Ramps = std::array<std::vector<std::uint16_t>, 3>;  // red, green, blue
  struct Profile {
    std::string file, bytes;
    Ramps curves;  // empty: it has no calibration
  };
  struct Monitor {
    xcb_randr_crtc_t crtc;
    xcb_randr_output_t output;
    std::string name;
  };

  void read_profiles(const std::map<std::string, std::string> &files);
  void apply();
  void apply_to(const Monitor &monitor);
  void tell_programs(const std::vector<Monitor> &lit);
  std::vector<Monitor> lit() const;  // those that show something, in the order that programs count them
  Ramps read(xcb_randr_crtc_t crtc) const;
  void write(xcb_randr_crtc_t crtc, const Ramps &ramps) const;
  Ramps warmed(const Ramps &ramps) const;
  Ramps without_ours(Ramps now, const Ramps *curves) const;
  static void on_event(int fd, void *self);

  X11 x_;
  bool usable_ = false, on_ = false;
  std::uint8_t first_event_ = 0;
  std::uint32_t kelvin_ = 0;
  std::map<std::string, Profile> profiles_;
  std::map<xcb_randr_crtc_t, Ramps> before_;  // may be another program's calibration, so they are kept
  // What programs have been told: of an output, or of the screen when that is 0.
  using Place = std::pair<xcb_randr_output_t, std::string>;
  std::map<Place, std::string> told_;
};

}  // namespace nde
