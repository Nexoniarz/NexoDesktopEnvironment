// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The windows of one program as small pictures beside the taskbar: a click goes
// to one, and the cross (or the middle button) closes it.
#pragma once

#include <NTK/N_Menu_Window.H>

#include <functional>
#include <string>
#include <vector>

#include "tasks.hpp"

class N_Image;

namespace nde {

class Previews : public N_Menu_Window {
 public:
  struct Host {
    std::function<IconPixels(xcb_window_t w, int width, int height)> picture;
    std::function<void(xcb_window_t w)> activate, close;
  };
  explicit Previews(Host host);
  ~Previews() override;

  // Which of these windows fit into `width` and `height`, side by side or one above the other.
  static std::size_t most(int width, int height, bool standing);
  void set(const std::vector<Task> &windows, xcb_window_t active, N_Image *icon, const std::string &program, bool standing);
  bool shows(const std::vector<Task> &windows, xcb_window_t active);  // just these
  void present();  // after it has got its place
  bool under_pointer();
  void hide() override;

 protected:
  void draw() override;

 private:
  static void on_look(void *self);  // the pictures follow what the windows show
  void look();

  Host host_;
  std::vector<Task> windows_;
  xcb_window_t active_ = XCB_WINDOW_NONE;
};

}  // namespace nde
