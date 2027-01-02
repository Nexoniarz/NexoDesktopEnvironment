// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A list of processes in columns; the more one uses, the stronger its colour.
#pragma once

#include <NTK/N_Group.H>

#include <sys/types.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class N_Scrollbar;

namespace nexo {

// A process, or the group with it at its head.
struct Key {
  pid_t pid = 0;
  std::uint64_t started = 0;
  bool group = false;
  bool operator==(const Key &) const = default;
};

struct Column {
  int id = 0;  // for sorting
  std::string name, total;  // the total is above the name
  int width = 0;            // the first gets what is left
  bool number = true;       // to the right
  double heat = 0;
};

struct Line {
  enum class Fold { Never, Closed, Open };
  struct Cell {
    std::string text;
    double heat = 0;  // 0 to 1
  };
  Key key;
  bool heading = false;  // only its first cell, and it can't be chosen
  Fold fold = Fold::Never;
  bool inside = false;   // of the group above
  bool warns = false;    // the second cell is about something wrong
  std::string icon;
  std::vector<Cell> cells;
};

class Table : public N_Group {
 public:
  struct Host {
    std::function<void()> chosen;
    std::function<void(int column)> sort;
    std::function<void(const Key &)> fold;
    std::function<void(int x, int y)> menu;
  };
  Table(int x, int y, int w, int h, Host host);
  bool has_room(const std::vector<Column> &columns) const;  // for all of them

  // Columns that don't fit are left out, the later ones first.
  void set(std::vector<Column> columns, std::vector<Line> lines, int sorted_by, bool down);
  const Key *chosen() const;
  void choose(const Key &key);  // and shows it
  void to_top();

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 protected:
  void draw() override;

 private:
  int inner_width() const;
  std::size_t shown_columns() const;
  int left_of(std::size_t column) const;
  int line_at(int y) const;  // -1: none
  int find(const Key &key) const;
  void step(int by);
  void go(int line);
  void scroll_to(int top);
  void draw_head();
  void draw_line(const Line &line, int y, bool under_pointer);

  Host host_;
  std::vector<Column> columns_;
  std::vector<Line> lines_;
  Key chosen_;
  int sorted_by_ = 0, top_ = 0, over_ = -1;
  bool down_ = false;
  N_Scrollbar *bar_;
};

}  // namespace nexo
