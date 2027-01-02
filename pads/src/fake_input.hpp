// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Presses keys and moves the pointer as a keyboard and a mouse do, with XTest.
#pragma once

#include <cstdint>
#include <string>

#include "x11.hpp"

namespace nde {

class FakeInput {
 public:
  FakeInput();
  bool ok() const { return works_; }

  void move(int x, int y);  // from where it is
  void button(int number, bool down);
  // "Ctrl+Shift+a": the ones in front are held while the last one is pressed.
  void keys(const std::string &combination, bool down);
  void code(std::uint8_t keycode, bool down);

 private:
  void send(std::uint8_t type, std::uint8_t detail, int x = 0, int y = 0);
  X11 x_;
  bool works_ = false;
};

}  // namespace nde
