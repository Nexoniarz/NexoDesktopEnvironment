// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The files of a folder, as icons or as a list.
#pragma once

#include <NTK/N_Group.H>

#include <chrono>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "listing.hpp"
#include "options.hpp"
#include "thumbnails.hpp"

class N_Input;
class N_Scrollbar;

namespace nexo {

class FileView : public N_Group {
 public:
  struct Host {
    std::function<void()> used;            // the mouse or the keyboard came to this one
    std::function<void()> open;            // the selected ones
    std::function<void(const Item &)> open_aside;  // the middle button
    std::function<void(int x, int y)> menu;  // for the selected ones, or for the folder
    std::function<void()> selected;        // others are selected
    std::function<void(Sort by)> sort;     // the head of a column was pressed
    std::function<void(const Item &, const std::string &)> rename;
    std::function<void(const std::vector<std::filesystem::path> &, const std::filesystem::path &folder)> drop;
  };
  using Paths = std::set<std::filesystem::path>;

  FileView(int x, int y, int w, int h, Host host, const nde::MimeTypes &types, const Options &options);
  ~FileView() override;
  FileView(const FileView &) = delete;
  FileView &operator=(const FileView &) = delete;

  // Files that are selected stay so while they are there.
  void set_items(std::vector<Item> items);
  void set_nothing(std::string text) { nothing_ = std::move(text); }  // what an empty folder says
  void set_look(const Look &look);
  void options_changed();
  void set_trash(bool on) { trash_ = on; }  // then it shows where things were
  void pass_escape(bool on) { pass_escape_ = on; }  // it is for the window, also while files are selected
  void set_far(bool on) { far_ = on; }  // the files are in the network
  void mark(bool on);  // of two views side by side, the one that is used
  const std::vector<Item> &items() const { return items_; }

  std::vector<Item> selected() const;
  void select(Paths paths);  // and shows the first of them
  void select_all();
  void select_others();
  void to_top();
  void ask_name(const std::filesystem::path &file);  // edits it in its place

  int handle(int event) override;
  void resize(int x, int y, int w, int h) override;

 protected:
  void draw() override;

 private:
  struct Box {
    int x, y, w, h;
    bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    bool meets(const Box &o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
  };
  struct Column {
    std::string name;
    Sort sort;
    int x, w;
  };

  int count() const { return static_cast<int>(items_.size()); }
  const Item &item(int i) const { return items_[static_cast<std::size_t>(i)]; }
  bool is_selected(int i) const { return selected_.contains(item(i).path); }
  bool list() const { return look_.layout == Layout::List; }
  bool beside() const { return look_.layout == Layout::Beside; }
  int icon_size() const;
  int row_height() const;  // of the list
  int cell_height() const;
  int least_cell_width() const;
  int inner_width() const;
  int columns() const;       // of icons side by side
  int cell_width() const;    // what is left over is shared among them
  int content_top() const;   // where the first line is when nothing is scrolled
  int content_height() const;
  int room_height() const;
  std::vector<Column> list_columns() const;
  Box box_of(int i) const;   // on the window, scrolled
  Box text_box(int i) const;
  int item_at(int x, int y) const;  // -1 for none

  void arrange();
  void scroll_to(int top);
  void show_item(int i);
  void changed_selection();
  void go(int to, bool extend);
  void click(int i);
  bool press();
  bool drag();
  bool release();
  bool key();
  void jump(const std::string &typed);
  int drop_target() const;   // the folder under what is dragged; -1: this one
  void end_naming(bool take);

  void draw_head();
  void draw_icon(int i);
  void draw_beside(int i);
  void draw_ground(int i);  // of one that is selected, or that a drag is over
  void draw_use(const Item &item, int x, int y, int w);  // how full a disk is
  void draw_line(int i);
  void draw_picture(int i, int x, int y, int w, int h, int size);

  Host host_;
  const nde::MimeTypes &types_;
  const Options &options_;
  nde::Thumbnails thumbnails_;
  std::vector<Item> items_;
  std::string nothing_;
  Paths selected_;
  bool trash_ = false, far_ = false, marked_ = false, pass_escape_ = false;
  Look look_;
  int top_ = 0;                    // how far it is scrolled
  int cursor_ = -1, anchor_ = -1;  // where the keys are, and where a range begins

  enum class Held { Nothing, Item, Rubber };
  Held held_ = Held::Nothing;
  int press_x_ = 0, press_y_ = 0;  // the latter in the content, as it may scroll
  std::optional<Box> rubber_;
  Paths before_rubber_;
  bool open_on_release_ = false;    // with one click, unless it becomes a drag
  bool single_on_release_ = false;  // several were selected: a click leaves one, a drag takes all

  bool dragged_over_ = false;
  int drop_on_ = -1;
  std::vector<std::filesystem::path> dropped_;
  std::filesystem::path dropped_on_;
  static void on_dropped(void *self);
  static inline bool dragging_ = false;  // from any window of ours

  std::string typed_;
  std::chrono::steady_clock::time_point typed_at_;

  N_Scrollbar *bar_;
  N_Input *name_ = nullptr;  // while a name is edited
  std::filesystem::path named_;
};

void use_texts_of(const Options &options);  // for the next two
std::string time_text(std::int64_t time);
std::string bytes_text(std::uint64_t bytes);
std::string things_text(std::uint64_t count);  // "3 things"
std::string kind_text(const Item &item, const nde::MimeTypes &types);  // "Folder", "PNG image"

}  // namespace nexo
