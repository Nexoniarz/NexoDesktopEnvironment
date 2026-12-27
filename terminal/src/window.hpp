// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The window: tabs, the terminal, a menu, and the keys for them.
#pragma once

#include <NTK/N_Double_Window.H>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "options.hpp"
#include "preferences.hpp"
#include "screen.hpp"
#include "search_bar.hpp"
#include "session.hpp"
#include "settings_client.hpp"
#include "tabs.hpp"

namespace nexo {

struct Start {
  std::vector<std::string> command;  // empty: the user's shell
  std::string folder;                // empty: where this program is
  std::string title;                 // instead of what the program says
  int columns = 100, rows = 28;
};

class TerminalWindow : public N_Double_Window {
 public:
  explicit TerminalWindow(Start start);
  ~TerminalWindow() override;

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 private:
  void add_tab(const std::vector<std::string> &command, const std::string &folder);
  void show_tab(int tab);
  void close_tab(int tab, bool ask);
  void move_tab(int from, int to);
  void close_window();
  void tabs_changed();
  void lay_out();
  static void on_news(void *);  // from the threads of the sessions
  void look_at_news();

  bool shortcut();
  void show_menu(const std::string &link);
  void open_link(const std::string &link);
  void new_window();
  void zoom(int size);  // 0: as in the options
  void toggle_fullscreen();
  void find();
  void end_find();
  void options_changed();
  void use_desktop_look();

  Start start_;
  Options options_, saved_;  // as used and as in the file; zooming is only for now
  nde::SettingsClient settings_;
  std::vector<std::unique_ptr<Session>> sessions_;
  int chosen_ = 0;
  std::string shown_title_;
  Tabs *tabs_ = nullptr;
  Screen *screen_ = nullptr;
  SearchBar *search_ = nullptr;
  std::unique_ptr<Preferences> preferences_;
};

}  // namespace nexo
