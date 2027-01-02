// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The desktop on one monitor: the wallpaper, and on the first one the icons.
#pragma once

#include <NTK/N_RGB_Image.H>
#include <NTK/N_Shell_Window.H>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "files.hpp"
#include "places.hpp"
#include "settings_client.hpp"
#include "soft_text.hpp"
#include "wallpaper.hpp"

class N_Box;
class N_Input;

namespace nde {

class Menu;
class StylePicker;

class Screen : public N_Shell_Window {
 public:
  struct Host {
    std::function<void(const Entry &)> open, unmount, tell;  // tell: about a disk
    std::function<void(const std::vector<Entry> &)> trash, show_properties;
    std::function<void(Menu &, const std::vector<Entry> &)> add_programs;  // that open these files
    std::function<void(const Entry &, const std::string &)> rename;
    std::function<void()> make_folder, open_terminal;
    std::function<void()> open_folder, open_settings;  // empty when there is nothing for it
    std::function<void()> choose_picture, next_picture;
  };

  Screen(int number, SettingsClient &settings, Places &places, Host host);
  ~Screen() override;

  void set_style(const WallpaperStyle &style);
  bool outdated() const { return wallpaper_.outdated(); }  // the theme is another one
  void set_entries(std::vector<Entry> entries);
  void room_changed() { arrange(); }  // the taskbar came or went
  void select_file(const std::filesystem::path &file);
  void ask_name(const std::filesystem::path &file);  // edits the name of an entry, in its place
  bool busy() const;  // a menu or the picker is open

 protected:
  void draw() override;
  int handle(int event) override;

 private:
  struct Cell {
    int x, y;
  };
  struct Grid {
    int x, y, columns, rows;
    int step_x, step_y;  // from one cell to the next: they fill the screen to its edges
    Cell cell(Slot slot) const;
  };
  Grid grid() const;
  void arrange();  // after changes of the entries or of the room for them
  int entry_at(int x, int y) const;  // -1 for none
  N_Image *picture_of(const Entry &entry);
  void draw_entry(const Entry &entry, Cell cell, bool selected);
  void select(int index);  // only this one, or none
  void toggle(int index);  // it joins the chosen ones, or leaves them
  void select_all();
  bool is_chosen(std::size_t index) const { return index < chosen_.size() && chosen_[index]; }
  std::vector<Entry> chosen_files() const;
  void press(int index);  // a button of the mouse
  void sweep();           // chooses what the frame touches
  std::array<int, 4> frame() const;
  bool press_key(int key);
  int next_entry(int key) const;
  bool drag();
  void drop();
  void end_naming(bool take);
  void show_menu();
  void show_entry_menu(const Entry &entry);
  void show_files_menu(const std::vector<Entry> &files);
  void pick_style();

  SettingsClient &settings_;
  Places &places_;
  Host host_;
  WallpaperStyle style_;
  Wallpaper wallpaper_;
  SoftText soft_text_;
  std::map<std::string, std::unique_ptr<N_RGB_Image>> pale_;  // of icons, by name
  std::vector<Entry> entries_;
  std::vector<std::optional<Slot>> slots_;  // of the entries; none: no room
  Grid arranged_{};
  int selected_ = -1;  // what the keys start from; it is one of the chosen ones
  std::vector<bool> chosen_, before_;  // of the entries; before_: when the frame was begun
  bool in_menu_ = false, dragging_ = false;
  bool sweeping_ = false;     // a frame is being drawn
  bool only_one_ = false;     // several are chosen, and one was pressed: without a move it will be the only one
  Cell swept_from_{};
  Cell grabbed_{};  // where in its cell the selected entry was pressed
  N_Input *name_ = nullptr;  // while a name is edited
  std::filesystem::path named_;
  N_Box *spot_;  // where a popover belongs
  std::unique_ptr<StylePicker> picker_;
};

}  // namespace nde
