// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The start screen: tiles on the whole screen, all programs, and search.
#pragma once

#include <NTK/N_Group.H>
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
#include "command.hpp"
#include "desks.hpp"
#include "finder.hpp"
#include "settings.hpp"
#include "store_window.hpp"
#include "tasks.hpp"

class N_Box;
class N_Button;
class N_Input;
class N_Scrollbar;
class N_Search_Input;

namespace nde {

class Menu;
class StylePicker;
class UserKey;
class TimeText;

constexpr int kGroupGap = 32;     // between columns of tiles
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
    std::function<void()> reload;                          // reads the programs again
    std::function<std::vector<Desk>()> desks;              // the workspaces; empty: they aren't shown
    std::function<void(std::size_t)> go_to_desk;
    // What is new about a program, for its tile.
    std::function<std::optional<LiveText>(const App &)> live;
    std::function<void()> open_weather;                    // the forecast, or where to choose a place
    std::function<bool(const char *setting)> wants;        // a setting that is on or off
    std::function<std::string()> motion;                   // kStartMotion, as it is set
  };

  StartScreen(const Apps &apps, std::filesystem::path file, Host host);
  ~StartScreen() override;

  void open();
  void close();
  void toggle();
  void refresh();  // the programs were read again
  void tick();     // the time is another one
  void look_at_live();   // something may be new
  void look_at_desks();  // other windows, or another workspace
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
  const App *app_of(const std::string &id) const;  // or what stands for the desktop or the weather
  std::optional<LiveText> live_of(const Tile &tile) const;
  void keep_menu(Menu &menu, const char *id, const char *text, const char *symbol);
  void arrange();
  void scroll_to(int offset);
  void glide_to(int offset);  // the same, but not at once
  void move_board(int offset);
  static void on_scroll(void *self);
  void show_view(View view);
  // One view pushes the other away.
  void start_slide(bool back);
  void slide();
  void end_slide();
  static void on_slide(void *self);
  void press(const std::string &id, AppTile &tile);
  void set_goal(AppTile &tile, const Place &place) const;
  int page_x(int page) const;  // where that column of tiles begins
  int heads() const;           // the room for the names of groups: none without names
  int rows() const;            // of tiles
  void place_heads(const std::vector<Tile> &tiles, const std::vector<Place> &places);

  // Groups and bookmarks: see start_groups.cpp.
  void add_group_menu(Menu &menu, const std::string &id, const std::function<void()> &keep);
  void group_menu(std::size_t group, const N_Widget &at);
  void ask_group_name(std::size_t group);
  void end_naming(bool take);
  void bookmark_folder();
  void bookmark_address();
  void keep_bookmark(const std::string &name, const std::string &address);
  void remove(const std::string &id);  // from the start screen

  // What the search finds besides programs: see start_finding.cpp.
  void look_for_more();
  void fill_found();
  void found_more();
  const App *found(const std::string &id) const;  // nullptr if it isn't one of them
  void open_found(const std::string &id);
  bool found_menu(Menu &menu, const std::string &id);  // false if it isn't one of them
  void open_store(const StoreProgram &program, const std::string &icon, bool installed);
  void add_store_entry(Menu &menu, const App &app);

  // Changing the tiles with the mouse: see start_editing.cpp.
  void edit(bool on);
  void leave();  // that, or the start screen
  void store();
  bool edit_event(AppTile &tile, int event);
  void use_sign(const std::string &id, AppTile::Sign sign);
  void pick();
  void drag();
  void keep_places(bool all);  // where they are seen now: for all, or for those that have none yet
  void resize_tile(const std::string &id, TileSize size);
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
  // Programs as the user wants them: see start_groups.cpp.
  void edit_app(const std::string &id);
  void make_app();
  void add_hidden_menu(Menu &menu);
  void add_start_switch(Menu &menu, const App &app) const;
  void open_menu(Menu &menu, const N_Widget &at);
  void open_style();
  void restyle();  // after another pattern or colour

  const Apps &apps_;
  StartSettings settings_;
  App desktop_, weather_;  // for their tiles
  IconPixels screen_;      // what was seen before this came
  Host host_;
  View view_ = View::Tiles;
  N_Box *title_ = nullptr;
  UserKey *user_ = nullptr;
  TimeText *time_ = nullptr;
  N_Button *power_ = nullptr, *style_ = nullptr, *more_ = nullptr;
  N_Search_Input *search_ = nullptr;
  // With the tiles, or the list of all programs.
  class Board : public N_Group {
   public:
    Board() : N_Group(0, 0, 10, 10) {
      resizable(nullptr);
      end();
    }
    void place(int w, int h);

   protected:
    void draw() override;
  };
  Board *board_ = nullptr, *leaving_ = nullptr;  // the second only while it slides away
  bool back_ = false, sideways_ = false;         // where to
  std::chrono::steady_clock::time_point slid_;   // since when
  int goal_offset_ = 0;                          // where the wheel has turned to
  N_Scrollbar *bar_ = nullptr;
  DeskStrip *desks_ = nullptr;
  Backdrop backdrop_;
  std::unique_ptr<StylePicker> picker_;
  std::map<const N_Widget *, int> left_;  // of each child of the board, when not scrolled
  std::vector<AppTile *> tiles_;
  std::vector<Place> places_;  // of those, when the view has tiles
  Finder finder_;
  std::vector<App> found_;  // what it has found, as if they were programs
  std::unique_ptr<StoreWindow> store_window_;
  bool fill_later_ = false;  // a menu is open
  std::vector<N_Button *> heads_;       // of the groups, by number
  N_Input *name_ = nullptr;             // while the name of a group is written
  std::size_t named_ = 0;
  std::unique_ptr<Command> file_window_;
  bool editing_ = false, gliding_ = false;
  AppTile *held_ = nullptr;    // the button was pressed on it
  AppTile *picked_ = nullptr;  // goes with the pointer
  AppTile::Sign sign_ = AppTile::Sign::Nowhere;  // pressed
  // Each move begins with these again, so those that made room come back when it goes on.
  std::vector<Tile> tiles_before_, shown_before_;
  std::vector<Place> places_before_;
  Page goal_page_;             // where the picked one would go
  Spot goal_;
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
