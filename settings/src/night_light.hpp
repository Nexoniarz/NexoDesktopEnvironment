// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Makes the light of all monitors warmer, with their gamma ramps (RandR).
#pragma once

#include <xcb/randr.h>

#include <map>
#include <vector>

#include "x11.hpp"

namespace nde {

class NightLight {
 public:
  NightLight();
  ~NightLight();  // the light is as before again
  NightLight(const NightLight &) = delete;
  NightLight &operator=(const NightLight &) = delete;

  bool ok() const { return usable_; }
  void set(bool on, std::uint32_t kelvin);

 private:
  struct Ramps {
    std::vector<std::uint16_t> red, green, blue;
  };

  void apply();
  std::vector<xcb_randr_crtc_t> lit() const;  // those that show something
  Ramps read(xcb_randr_crtc_t crtc) const;
  void write(xcb_randr_crtc_t crtc, const Ramps &ramps) const;
  Ramps warmed(const Ramps &ramps) const;
  static void on_event(int fd, void *self);

  X11 x_;
  bool usable_ = false, on_ = false;
  std::uint8_t first_event_ = 0;
  std::uint32_t kelvin_ = 0;
  std::map<xcb_randr_crtc_t, Ramps> before_;  // may be a calibration, so they are kept
};

}  // namespace nde
