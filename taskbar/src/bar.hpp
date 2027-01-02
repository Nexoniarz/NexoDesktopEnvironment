// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The taskbar: Start, the programs, the tray, the clock, and the way to the
// desktop.
#pragma once

#include <NTK/N_Button.H>
#include <NTK/N_Popover.H>
#include <NTK/N_Shell_Window.H>

#include <functional>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "battery_alert.hpp"
#include "bluetooth_watch.hpp"
#include "apps.hpp"
#include "bar_buttons.hpp"
#include "changes.hpp"
#include "clock_panel.hpp"
#include "cue_player.hpp"
#include "media_keys.hpp"
#include "missed.hpp"
#include "music_view.hpp"
#include "place.hpp"
#include "previews.hpp"
#include "power.hpp"
#include "settings.hpp"
#include "start_screen.hpp"
#include "quick_panel.hpp"
#include "tasks.hpp"
#include "weather_view.hpp"

namespace nde {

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


 protected:
  void draw() override;

 private:
  void load_apps();
  void choose_first_pins();
  void update();
  void arrange();
  // Where a pinned button is dragged to.
  void drag(TaskButton &button);
  void save_settings() const;
  void follow_settings();
  void set_place(BarPlace place);
  void take_place();
  void take_shape();
  Rect screen_rect() const;
  Rect work_area() const;
  void open_beside(N_Popover &window, N_Widget &part);
  void put_beside(N_Popover &window, const N_Widget &part);
  int most_beside() const;  // how high such a window can be
  void add_place_settings(Menu &menu);

  // Hiding: see bar_hiding.cpp.
  void set_hiding(Hiding hiding);
  bool pointer_is_here() const;
  bool is_under_pointer() const;  // and no window is over it there
  bool has_to_stay() const;
  bool is_open_beside() const;  // something that belongs to it
  bool is_used() const;  // or the pointer is on it
  // Over the start screen while it is used, after a click on it has opened that.
  void stay_over_start();
  static void on_over_start(void *self);
  void watch();
  void come();
  void slide_to(int goal);
  void look_for_windows();
  void windows_moved();
  static void on_slide(void *self);
  static void on_watch(void *self);
  static void on_settled(void *self);

  void pass_click(const N_Widget *anchor);
  void open_start();
  void open_start_menu();
  void open_calendar();
  void light_clock(bool on);
  void fill_calendar();
  void missed_changed();
  void open_quick();
  void open_weather();
  void open_music();
  void music_changed();
  void weather_changed();
  void open_settings_program(const std::string &page);
  void sources_changed();
  void open_settings();
  void press(TaskButton &button);
  void open_windows(TaskButton &button);
  // Pictures of a program's windows: see bar_previews.cpp.
  TaskButton *button_of(const std::string &key) const;
  void hovered(TaskButton &button, bool on);
  bool show_previews(TaskButton &button);  // false if there are too many
  void hide_previews();
  void refresh_previews();
  static void on_hover(void *self);
  static void on_preview(void *self);
  void open_context(TaskButton &button);
  void add_actions(const App &app, Menu &menu);
  void show_menu(Menu &menu, const N_Widget &at);
  void show_menu_at(Menu &menu, int along);
  void start(const App &app, const std::vector<std::string> &command);
  void start_id(const std::string &id);
  std::vector<Desk> desks();  // for Start, and the dots
  void look_at_desks();
  std::optional<LiveText> live(const App &app) const;  // the same
  void tick();
  static void on_tick(void *self);
  static int on_event(int event);

  Apps apps_;
  TaskbarSettings settings_;
  Tasks tasks_;
  Power power_;
  std::unique_ptr<StartScreen> start_screen_;
  std::unique_ptr<ClockPanel> calendar_;
  std::unique_ptr<MissedNotifications> missed_;
  std::unique_ptr<QuickPanel> quick_;
  WeatherSource weather_;
  std::unique_ptr<WeatherView> weather_view_;
  std::unique_ptr<MusicView> music_view_;
  std::unique_ptr<Previews> previews_;
  std::string hovered_, previews_of_;  // the keys of buttons, or nothing
  int preview_lingers_ = 0;
  N_Button *start_ = nullptr, *desktop_ = nullptr;
  WorkspaceDots *dots_ = nullptr;
  ClockButton *clock_ = nullptr;
  StatusButton *status_ = nullptr;
  WeatherButton *weather_button_ = nullptr;
  MusicButton *music_button_ = nullptr;
  Tray *tray_ = nullptr;
  std::vector<TaskButton *> buttons_;
  bool seconds_ = false;     // on the clock
  std::time_t ticked_ = 0;
  std::string time_;
  int programs_end_ = 0;      // where the buttons have to stop
  BarPlace place_;
  Hiding hiding_ = Hiding::Off;
  bool covered_ = false;      // by a window, or it would be; only looked at for Smart
  int goal_ = 0;              // where place_.out slides to
  int lingers_ = 0;
  bool menu_open_ = false;    // the buttons stay as they are while it is
  bool update_later_ = false;
  std::unique_ptr<Sources> sources_;  // they call the others
  std::unique_ptr<Osd> osd_;                 // the next two show in it
  std::unique_ptr<Changes> changes_;
  std::unique_ptr<MediaKeys> media_keys_;
  std::unique_ptr<CuePlayer> cue_player_;
  BatteryAlert battery_alert_;
  std::unique_ptr<BluetoothWatch> bluetooth_watch_;  // of sources_
};

}  // namespace nde
