// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The start screen: tiles on the whole screen, all programs, and search.
#pragma once

#include <NTK/N_Shell_Window.H>

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app_tile.hpp"
#include "apps.hpp"
#include "backdrop.hpp"
#include "settings.hpp"
#include "tasks.hpp"

class N_Box;
class N_Button;
class N_Scrollbar;
class N_Search_Input;

namespace nde {

class Menu;
class StylePicker;
class UserKey;

constexpr int kStartMargin = 64;  // at the left and the right

class StartScreen : public N_Shell_Window {
 public:
  struct Host {
    std::function<void(const App &)> start;
    std::function<void(const App &, Menu &)> add_actions;  // the program's own, and pinning
    std::function<void(Menu &)> add_power;
    std::function<void(Menu &)> add_user;                  // the settings of the account, and the session
    std::function<IconPixels(int width, int height)> picture;  // of the screen as it is now
    std::function<void()> shown;                           // it is on the screen now
  };

  StartScreen(const Apps &apps, std::filesystem::path file, Host host);
  ~StartScreen() override;

  void open();
  void close();
  void toggle();
  void refresh();  // the programs were read again
  // The window in use, as the window manager says: when another one is
  // chosen, the start screen goes.
  void active_window(unsigned long window);

  StartSettings &settings() { return settings_; }
  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 protected:
  void draw() override;

 private:
  static void on_appear(void *self);
  void appear();
  enum class View { Tiles, All, Found };

  void choose_first_tiles();
  void fill();  // the board, with what the view shows
  void fill_tiles();
  void fill_list(const std::vector<std::pair<std::string, std::vector<const App *>>> &groups);
  void add_heading(const std::string &text, int x, int y, int w);
  AppTile &add_app(const App &app);
  const App *app_of(const std::string &id) const;  // or what stands for the desktop
  void arrange();
  void scroll_to(int offset);
  void show_view(View view);
  void press(const std::string &id, AppTile &tile);
  void set_goal(AppTile &tile, const Place &place) const;

  // Changing the tiles with the mouse: see start_editing.cpp.
  void edit(bool on);
  void leave();  // that, or the start screen
  void store();
  bool edit_event(AppTile &tile, int event);
  void use_sign(const std::string &id, AppTile::Sign sign);
  void pick();
  void drag();
  void move_picked(const std::string &to);  // to the place of another tile, or to the end
  void drop();
  void let_go();  // of everything that is held, before the tiles go
  void place_again();
  void move_tile(AppTile &tile, int x, int y);  // x as if not scrolled
  void start_gliding();
  bool glide();  // a step to where they belong; false when there is nothing more to do
  static void on_hold(void *self);
  static void on_glide(void *self);
  void open_context(const std::string &id, AppTile &tile);
  void open_power();
  void open_own_menu();
  void open_menu(Menu &menu, const N_Widget &at);
  void open_style();
  void restyle();  // after another pattern or colour

  const Apps &apps_;
  StartSettings settings_;
  App desktop_;            // for its tile
  IconPixels screen_;      // what was seen before this came
  Host host_;
  View view_ = View::Tiles;
  N_Box *title_ = nullptr;
  UserKey *user_ = nullptr;
  N_Button *power_ = nullptr, *style_ = nullptr, *more_ = nullptr;
  N_Search_Input *search_ = nullptr;
  N_Group *board_ = nullptr;
  N_Scrollbar *bar_ = nullptr;
  Backdrop backdrop_;
  std::unique_ptr<StylePicker> picker_;
  std::map<const N_Widget *, int> left_;  // of each child of the board, when not scrolled
  std::vector<AppTile *> tiles_;
  bool editing_ = false, gliding_ = false;
  AppTile *held_ = nullptr;    // the button was pressed on it
  AppTile *picked_ = nullptr;  // goes with the pointer
  AppTile::Sign sign_ = AppTile::Sign::Nowhere;  // pressed
  std::string over_;           // the tile under the pointer
  int held_x_ = 0, held_y_ = 0;  // where it was pressed; when picked, inside the tile
  int board_width_ = 0, offset_ = 0;
  int place_y_ = 0, rise_ = 0;  // where it is in the end, and from how far below it comes
  std::chrono::steady_clock::time_point opened_;
  unsigned long active_before_ = 0;
  bool was_active_ = false;
  bool menu_open_ = false;
  bool pushed_beside_ = false;
};

}  // namespace nde
