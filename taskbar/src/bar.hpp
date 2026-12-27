// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The taskbar: Start, the programs, the clock, and the way to the desktop.
#pragma once

#include <NTK/N_Button.H>
#include <NTK/N_Shell_Window.H>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apps.hpp"
#include "pins.hpp"
#include "tasks.hpp"

class N_RGB_Image;

namespace nde {

class TaskButton;
class Menu;

class Bar : public N_Shell_Window {
 public:
  explicit Bar(std::function<void()> quit);
  ~Bar() override;

  bool ok() const { return tasks_.ok(); }
  void resize(int x, int y, int w, int h) override;

 protected:
  void draw() override;

 private:
  void load_apps();
  void choose_first_pins();
  void update();
  void arrange();
  void open_start();
  void press(TaskButton &button);
  void open_windows(TaskButton &button);
  void open_context(TaskButton &button);
  void show_menu(Menu &menu, const N_Widget &at);
  void start(const App &app);
  void tick();
  static void on_tick(void *self);
  static int on_event(int event);

  Apps apps_;
  Pins pins_;
  Tasks tasks_;
  N_Button *start_ = nullptr, *clock_ = nullptr, *desktop_ = nullptr;
  std::vector<TaskButton *> buttons_;
  std::string time_;
  bool menu_open_ = false;    // the buttons stay as they are while it is
  bool update_later_ = false;
};

}  // namespace nde
