// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The windows the window manager lists, kept up to date.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "x11.hpp"

namespace nde {

struct Task {
  xcb_window_t window = XCB_WINDOW_NONE;
  std::string title;
  std::vector<std::string> names;  // that tell the program, best first
  bool skip = false;               // not for taskbars
  bool attention = false;
  bool hidden = false;             // minimised
};

// Pixels as red, green, blue, alpha.
struct IconPixels {
  int width = 0, height = 0;
  std::vector<unsigned char> pixels;
};

class Tasks {
 public:
  // `changed` comes from the event loop, once for many changes; `lost` when
  // the X server is gone.
  Tasks(std::function<void()> changed, std::function<void()> lost);
  ~Tasks();
  Tasks(const Tasks &) = delete;
  Tasks &operator=(const Tasks &) = delete;

  bool ok() const { return x_.ok(); }
  const std::vector<Task> &all() const { return tasks_; }  // the oldest first
  xcb_window_t active() const { return active_; }
  IconPixels icon(xcb_window_t w, int size);

  void activate(xcb_window_t w) const { x_.activate(w); }
  void minimize(xcb_window_t w) const;
  void close(xcb_window_t w) const;
  void toggle_desktop() const;

 private:
  static void on_readable(int, void *self);
  static void on_changed(void *self);
  void drain();
  void handle(const xcb_property_notify_event_t &event);
  void read_list();
  void read(Task &task);
  void announce();

  X11 x_;
  struct {
    xcb_atom_t client_list, active, state, type, name, utf8, desktop_file, gtk_id, icon,
        change_state, close, showing, skip, attention, hidden, dock, desktop, notification;
  } a_{};
  std::vector<Task> tasks_;
  xcb_window_t active_ = XCB_WINDOW_NONE;
  std::function<void()> changed_, lost_;
  bool announced_ = false;
};

}  // namespace nde
