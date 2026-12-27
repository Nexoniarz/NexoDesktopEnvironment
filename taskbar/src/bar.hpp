// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The taskbar: Start, the programs, the tray, the clock, and the way to the
// desktop.
#pragma once

#include <NTK/N_Button.H>
#include <NTK/N_Shell_Window.H>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "battery_alert.hpp"
#include "apps.hpp"
#include "media_keys.hpp"
#include "power.hpp"
#include "settings.hpp"
#include "start_screen.hpp"
#include "quick_panel.hpp"
#include "tasks.hpp"

class N_Popover;

namespace nde {

class TaskButton;
class StatusButton;
class Tray;
class Menu;

class Bar : public N_Shell_Window {
 public:
  explicit Bar(std::function<void()> quit);
  ~Bar() override;

  bool ok() const { return tasks_.ok(); }
  void open();  // shows it, and takes in the tray's icons
  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

  // Where a pinned button is dragged to.
  void drag(TaskButton &button, int x);
  void save_settings() const;

 protected:
  void draw() override;

 private:
  void load_apps();
  void choose_first_pins();
  void update();
  void arrange();
  void set_small(bool small);
  void set_floating(bool floating);
  void take_place();
  void take_shape();
  void pass_click(const N_Widget *anchor);
  void open_start();
  void open_start_menu();
  void open_calendar();
  void open_quick();
  void open_settings_program(const std::string &page);
  void sources_changed();
  void open_settings();
  void press(TaskButton &button);
  void open_windows(TaskButton &button);
  void open_context(TaskButton &button);
  void add_actions(const App &app, Menu &menu);
  void show_menu(Menu &menu, const N_Widget &at);
  void show_menu_at(Menu &menu, int x);
  void start(const App &app, const std::vector<std::string> &command);
  void start_id(const std::string &id);
  void tick();
  static void on_tick(void *self);
  static int on_event(int event);

  Apps apps_;
  TaskbarSettings settings_;
  Tasks tasks_;
  Power power_;
  std::unique_ptr<StartScreen> start_screen_;
  std::unique_ptr<N_Popover> calendar_;
  std::unique_ptr<QuickPanel> quick_;
  N_Button *start_ = nullptr, *clock_ = nullptr, *desktop_ = nullptr;
  StatusButton *status_ = nullptr;
  Tray *tray_ = nullptr;
  std::vector<TaskButton *> buttons_;
  std::string time_;
  int programs_end_ = 0;      // where the buttons have to stop
  bool floating_ = false;     // round, with room around it
  bool menu_open_ = false;    // the buttons stay as they are while it is
  bool update_later_ = false;
  std::unique_ptr<Sources> sources_;  // they call the others
  std::unique_ptr<MediaKeys> media_keys_;
  BatteryAlert battery_alert_;
};

}  // namespace nde
