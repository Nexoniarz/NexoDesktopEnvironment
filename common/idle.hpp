// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// How long nobody has touched the keyboard or the mouse, as the X server knows it.
#pragma once

#include "x11.hpp"

namespace nde {

class Idle {
 public:
  Idle();
  bool server_gone() const { return !x_.ok(); }
  double seconds() const;  // 0 if the server doesn't tell

 private:
  X11 x_;
  bool works_ = false;
};

}  // namespace nde
