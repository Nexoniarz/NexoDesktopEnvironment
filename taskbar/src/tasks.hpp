// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The windows the window manager lists, kept up to date.
#pragma once

#include <functional>
#include <memory>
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

class WindowPictures;

class Tasks {
 public:
  // `changed` comes from the event loop, once for many changes; `lost` when
  // the X server is gone.
  // `start` when the user pressed the key for the start screen.
  Tasks(std::function<void()> changed, std::function<void()> lost, std::function<void()> start,
        std::function<void()> quick);
  ~Tasks();
  Tasks(const Tasks &) = delete;
  Tasks &operator=(const Tasks &) = delete;

  bool ok() const { return x_.ok(); }
  const std::vector<Task> &all() const { return tasks_; }  // the oldest first
  xcb_window_t active() const { return active_; }
  IconPixels icon(xcb_window_t w, int size);
  IconPixels picture(xcb_window_t w, int most_width, int most_height);  // of what it shows now

  void activate(xcb_window_t w) const { x_.activate(w); }
  void minimize(xcb_window_t w) const;
  void in_front(xcb_window_t w, bool on) const;  // a panel: over a window in full screen too
  void close(xcb_window_t w) const;
  void toggle_desktop() const;
  void fullscreen(xcb_window_t w) const;
  // Puts the windows of this workspace into `area`, in pixels of the screen.
  enum class Arrangement { Cascade, Stacked, SideBySide };
  struct Area {
    int x, y, w, h;
  };
  void arrange(Arrangement arrangement, const Area &area) const;

  IconPixels screen_picture(const Area &area, int most_width, int most_height);  // of what is seen there

  // The workspaces, with their windows from the lowest to the highest. Places are parts of
  // the whole screen, so the edges of it are at 0 and 1.
  struct Workspace {
    struct Window {
      const Task *task;  // until the next change
      double x, y, w, h;
    };
    std::string name;  // may be empty
    bool current = false;
    std::vector<Window> windows;
  };
  std::vector<Workspace> workspaces();
  void go_to_workspace(std::size_t number) const;

  // Whether windows that are seen reach into `area`, in pixels too. `changed`
  // also comes when they move or are shown, if that has been asked for.
  bool any_within(const Area &area);
  void follow_places(bool on);

  // When the key was pressed that asked for the start screen or the quick settings.
  xcb_timestamp_t asked_at() const { return asked_at_; }

 private:
  static void on_readable(int, void *self);
  static void on_changed(void *self);
  static void on_start(void *self);
  static void on_quick(void *self);
  void drain();
  void handle(const xcb_property_notify_event_t &event);
  void read_list();
  void read(Task &task);
  void listen(xcb_window_t w) const;
  void announce();

  X11 x_;
  std::unique_ptr<WindowPictures> pictures_;
  struct {
    xcb_atom_t client_list, active, state, type, name, utf8, desktop_file, gtk_id, icon,
        change_state, close, showing, skip, attention, hidden, dock, desktop, notification,
        start, fullscreen, in_front, maximized_x, maximized_y, workspace, current_workspace, extents,
        move_resize, workspace_count, workspace_names, stacking;
  } a_{};
  std::vector<Task> tasks_;
  xcb_window_t active_ = XCB_WINDOW_NONE;
  xcb_timestamp_t asked_at_ = XCB_CURRENT_TIME;
  std::function<void()> changed_, lost_, start_, quick_;
  bool announced_ = false;
  bool follows_places_ = false;
};

}  // namespace nde
