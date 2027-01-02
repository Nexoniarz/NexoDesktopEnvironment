// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The keyboard on the screen: for the mouse, a finger, or the cross of a
// controller. It has the letters of the layout in use, and never takes the
// keyboard away from the window that is typed into.
#pragma once

#include <NTK/N_Shell_Window.H>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "fake_input.hpp"
#include "pad.hpp"

class N_Button;

namespace nde {

class ScreenKeyboard : public N_Shell_Window {
 public:
  ScreenKeyboard(FakeInput &input, std::function<void(bool)> shown_changed);
  ~ScreenKeyboard() override;

  void toggle();
  void press(PadKey key);  // the cross goes about, the others type
  void show() override;
  void hide() override;

 private:
  struct Key {
    enum class Does : std::uint8_t { Type, Hold, Close };
    std::uint8_t code = 0;
    Does does = Does::Type;
    std::string name;  // empty: what the layout has there
    double x = 0, width = 1;
    int row = 0;
    N_Button *button = nullptr;
    bool held = false;  // for the next key
  };

  void make_keys();
  void fill();
  void name_keys();  // after the layout, or what is held, has changed
  void type(std::size_t key);
  void go(int across, int along);
  void mark();
  static void on_look(void *self);
  std::string letter(std::uint8_t code) const;
  bool holds(std::uint8_t code) const;

  FakeInput &input_;
  const std::function<void(bool)> shown_changed_;
  std::vector<Key> keys_;
  std::size_t chosen_ = 0;
  bool by_pad_ = false;  // the chosen one is shown
  int layout_ = 0;       // the group of the X server that the names are of
  std::uint8_t shift_ = 0, alt_gr_ = 0;
};

}  // namespace nde
