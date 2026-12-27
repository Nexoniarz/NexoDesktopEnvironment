// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The desktop on one monitor: the wallpaper, and on the first one the files.
#pragma once

#include <NTK/N_Shell_Window.H>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "files.hpp"
#include "settings_client.hpp"
#include "wallpaper.hpp"

class N_Box;

namespace nde {

class Menu;
class StylePicker;

class Screen : public N_Shell_Window {
 public:
  struct Host {
    std::function<void(const Entry &)> open;
    std::function<void()> open_folder, open_settings;  // empty when there is nothing for it
    std::function<void()> choose_picture;
  };

  Screen(int number, SettingsClient &settings, Host host);
  ~Screen() override;

  void set_style(const WallpaperStyle &style);
  void set_entries(std::vector<Entry> entries);
  bool busy() const;  // a menu or the picker is open

 protected:
  void draw() override;
  int handle(int event) override;

 private:
  struct Cell {
    int x, y;
  };
  std::vector<Cell> cells() const;  // of the entries there is room for
  int entry_at(int x, int y) const;  // -1 for none
  void draw_entry(const Entry &entry, Cell cell, bool selected) const;
  void select(int index);
  bool press_key(int key);
  int rows() const;
  void show_menu();
  void show_entry_menu(const Entry &entry);
  void pick_style();

  SettingsClient &settings_;
  Host host_;
  WallpaperStyle style_;
  Wallpaper wallpaper_;
  std::vector<Entry> entries_;
  int selected_ = -1;
  bool in_menu_ = false;
  N_Box *spot_;  // where a popover belongs
  std::unique_ptr<StylePicker> picker_;
};

}  // namespace nde
