// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the clock opens: the notifications nobody has seen, and a calendar.
#pragma once

#include <NTK/N_Calendar.H>
#include <NTK/N_Popover.H>

#include <functional>
#include <string>
#include <vector>

#include "device_lists.hpp"
#include "missed.hpp"

namespace nde {

// Without what a click does. `app` and `icon` are those of its program, or empty.
ListRow missed_row(const Missed &m, const std::string &app, const std::string &icon);

class ClockPanel : public N_Popover {
 public:
  explicit ClockPanel(std::function<void()> clear);

  void show_month(int year, int month) { calendar_->show_month(year, month); }
  // Not higher than `most`; without room for both the calendar gives way.
  void fill(const std::vector<ListRow> &rows, int most);

 private:
  void add_rows(const std::vector<ListRow> &rows, int height, int scrolled);

  std::function<void()> clear_;
  N_Calendar *calendar_;
};

}  // namespace nde
