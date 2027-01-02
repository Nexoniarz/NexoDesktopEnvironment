// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The terminals of the tab that is shown, beside and above each other. The
// screens stay when another tab is shown and get its terminals, as making one
// (letters, OpenGL) takes longer than anybody wants to wait for a tab.
#pragma once

#include <NTK/N_Group.H>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "screen.hpp"
#include "splits.hpp"

namespace nexo {

struct TabPage {
  explicit TabPage(int first) : splits(first), chosen(first) {}
  Session &session() const { return *sessions.at(chosen); }

  std::map<int, std::unique_ptr<Session>> sessions;  // by the numbers that `splits` has
  Splits splits;
  int chosen;              // has the keyboard
  bool maximised = false;  // only that one is seen
};

class SplitView : public N_Group {
 public:
  struct Host {
    std::function<bool()> shortcut;
    std::function<void(const std::string &link)> menu, open;
    std::function<bool(const std::string &text)> may_paste;
    std::function<void()> chosen;  // another terminal has the keyboard
  };
  SplitView(int x, int y, int w, int h, const Options &options, Host host);

  // Has to be called again after a change of the page, and with nullptr before
  // a terminal in it goes away.
  void show_page(TabPage *page);
  Screen &screen() const { return *chosen_; }
  Screen *screen_of(const Session &session) const;
  Area area() const { return {x(), y(), w(), h()}; }
  void options_changed();
  void set_behind(const vt::ImagePtr &picture);

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;
  void draw() override;

 private:
  Screen *new_screen();
  void lay_out();
  void focused(const Screen *screen);
  int border_at_pointer() const;  // -1: none

  const Options &options_;
  Host host_;
  std::vector<Screen *> screens_;  // the group owns them
  Screen *chosen_ = nullptr;
  TabPage *page_ = nullptr;
  vt::ImagePtr behind_;
  bool laying_out_ = false;
  int dragged_ = -1, drag_offset_ = 0;
};

}  // namespace nexo
