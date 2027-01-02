// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window: menu bar, tabs, their terminals, and what the keys do.
#pragma once

#include <NTK/N_Double_Window.H>

#include <memory>
#include <string>
#include <vector>

#include "actions.hpp"
#include "options.hpp"
#include "preferences.hpp"
#include "search_bar.hpp"
#include "session.hpp"
#include "settings_client.hpp"
#include "split_view.hpp"
#include "tabs.hpp"

class N_Menu_Bar;
namespace nde {
class Menu;
}

namespace nexo {

struct Start {
  std::vector<std::string> command;  // empty: as in the options
  std::string folder;                // empty: as in the options, or where this program is
  std::string title;                 // instead of what the program says
};

class TerminalWindow : public N_Double_Window {
 public:
  explicit TerminalWindow(Start start);
  ~TerminalWindow() override;

  void show() override;
  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 private:
  TabPage &page() const { return *pages_[static_cast<std::size_t>(chosen_)]; }
  Screen &screen() const { return view_->screen(); }
  std::unique_ptr<Session> new_session(const std::vector<std::string> &command, const std::string &folder);
  void add_tab(const std::vector<std::string> &command, const std::string &folder);
  void show_tab(int tab);
  void close_tab(int tab, bool ask);
  void close_others();
  void move_tab(int from, int to);
  void split(bool below);
  void choose_terminal(int terminal);
  void close_terminal(int tab, int terminal, bool ask);
  void close_window();
  std::string title_of(const TabPage &page) const;
  void tabs_changed();
  void lay_out();
  static void on_news(void *);  // from the threads of the sessions
  void look_at_news();
  bool look_at_news(TabPage &page, int terminal, Session &session);  // true: the tabs look different

  bool shortcut();
  bool act(Action action);  // false: there is nothing to do, so the key is the program's
  bool act_on_tabs(Action action);
  bool act_on_splits(Action action);
  bool act_on_text(Action action);
  void add_action(nde::Menu &menu, Action action);
  void add_check(nde::Menu &menu, Action action, bool on);
  void fill_menu_bar(nde::Menu &menu);
  void show_menu(const std::string &link);
  bool may_paste(const std::string &text) const;
  void open_link(const std::string &link);
  void open_folder();
  void new_window();
  void zoom(int size);  // 0: as in the options
  void toggle_menu_bar();
  void toggle_fullscreen();
  void show_preferences();
  void find();
  void end_find();
  void save_options();
  void options_changed();
  void use_ground();
  void use_desktop_look();

  Start start_;
  Options options_, saved_;  // as used and as in the file; zooming is only for now
  nde::SettingsClient settings_;
  std::vector<std::unique_ptr<TabPage>> pages_;
  int chosen_ = 0, next_terminal_ = 0;
  std::vector<std::string> closed_;  // the folders of tabs, to open them again
  std::string shown_title_, picture_;
  N_Menu_Bar *menu_bar_ = nullptr;
  nde::Tabs *tabs_ = nullptr;
  SplitView *view_ = nullptr;
  SearchBar *search_ = nullptr;
  std::unique_ptr<Preferences> preferences_;
};

}  // namespace nexo
