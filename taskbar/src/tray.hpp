// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The tray: the icons of programs that run in the background.
#pragma once

#include <NTK/N_Group.H>

#include <functional>
#include <memory>
#include <vector>

#include "embedded_tray.hpp"
#include "tray_items.hpp"

class N_Button;

namespace nde {

class TrayButton;

class Tray : public N_Group {
 public:
  explicit Tray(std::function<void()> changed);  // it needs another width
  ~Tray() override;

  void open(xcb_window_t bar);  // the bar is on the screen
  int wanted_length() const;  // along the bar
  // `along` is where it begins on the bar, `across` and `thick` are the bar's.
  void arrange(int along, int across, int thick, bool vertical);
  bool menu_open() const { return menu_open_; }

 private:
  void update();
  void press(TrayButton &button);
  void open_menu(const TrayItems::Item &item);
  static void show_menu(void *self);

  std::function<void()> changed_;
  EmbeddedTray embedded_;
  std::unique_ptr<TrayItems> items_;  // none without a session bus
  std::vector<TrayButton *> buttons_;
  N_Button *more_ = nullptr;
  bool vertical_ = false;
  int hidden_ = 0;         // icons there is no room for, or with nothing to tell
  bool all_ = false;       // the user wants to see those too
  bool menu_open_ = false;
  bool update_later_ = false;
  TrayItems::Item menu_item_;  // whose menu has arrived, and
  std::vector<TrayMenuEntry> menu_;  // is shown by the next show_menu()
};

}  // namespace nde
