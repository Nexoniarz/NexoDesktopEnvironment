// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Which processes have windows, and whether these still answer.
#pragma once

#include <sys/types.h>

#include <chrono>
#include <map>
#include <set>

#include "apps.hpp"
#include "usage.hpp"
#include "x11.hpp"

namespace nexo {

class Windows {
 public:
  Windows();

  // To be called again and again: each time they are asked for a sign of life.
  std::map<pid_t, Shown> look(const nde::Apps &apps);
  // As with the button in their title bars: programs can ask what to save. False if they have none.
  bool close(const std::set<pid_t> &processes);
  void keep_above(xcb_window_t window, bool on) const;

 private:
  using Clock = std::chrono::steady_clock;
  struct Window {
    pid_t pid = 0;
    Shown shown;
    bool can_answer = false;
    std::optional<Clock::time_point> asked;  // and it hasn't answered yet
  };
  Window learn(xcb_window_t id, const nde::Apps &apps) const;
  pid_t process_of(xcb_window_t id) const;
  void hear();

  nde::X11 x_;
  bool has_resources_ = false;
  std::map<xcb_window_t, Window> windows_;
};

}  // namespace nexo
