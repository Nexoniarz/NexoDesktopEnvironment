// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The settings from the couch: they come down from the top edge of the screen,
// with three kinds of pages at the left and a ribbon of those of one kind above them.
// Most pages are those of the window; everything works with the arrows, Space, Escape and Page Up and Down,
// which is what nexo-pads makes of a controller.
#pragma once

#include <NTK/N_Shell_Window.H>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "pad.hpp"
#include "window.hpp"

class N_Box;

namespace nexo {

class Overlay : public N_Shell_Window {
 public:
  // `pad`: whose letters the hints at the bottom have; none for those of a keyboard.
  Overlay(std::string program, std::optional<nde::PadKind> pad, bool with_music);
  ~Overlay() override;

  void show() override;
  void leave();  // up again, and then the program ends
  int handle(int event) override;

 private:
  class Ribbon;
  class Kinds;
  class Fade;
  void open(std::size_t place);
  void choose_kind(std::size_t kind, bool last = false);  // and its page that was open, or its last one
  void go(int by);  // to the next page, also of the next kind
  void show_now();  // the time, and the batteries of controllers
  void move_to(int y);
  void step();
  static void on_step(void *self);
  static void on_second(void *self);

  const std::vector<PlaceGroup> groups_;
  std::vector<std::size_t> opened_;  // the page of each kind
  N_Box *time_, *date_, *battery_, *hints_;
  Kinds *kinds_;
  Ribbon *ribbon_;
  SettingsWindow *content_;
  std::unique_ptr<Fade> fade_;
  std::chrono::steady_clock::time_point began_;
  bool leaving_ = false;
};

}  // namespace nexo
