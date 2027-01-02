// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// One notification on the screen: a white card in the top right corner. A
// click goes to the program, or, when there is something to choose, slides
// the card open and shows the choices as keys.
#pragma once

#include <NTK/N_Button.H>
#include <NTK/N_Shell_Window.H>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "notification.hpp"

class N_RGB_Image;
class N_Image;

namespace nde {

class Popup : public N_Shell_Window {
 public:
  struct Handlers {
    std::function<bool(const Popup &)> can_open;            // is there anywhere to go?
    std::function<void(Popup &)> open;                      // go to the program
    std::function<void(Popup &, const std::string &)> act;  // a choice, by its key
    std::function<void(Popup &)> dismiss;
    std::function<void(Popup &, bool)> attention;  // the user looks at it, or no longer
    std::function<void()> moved;                   // its size or place changed
  };

  Popup(Notification n, const Handlers &handlers);
  ~Popup() override;

  const Notification &notification() const { return n_; }
  void replace(Notification n);

  // The distance from the right edge now, while it slides in.
  int slide() const;
  bool busy() const { return inside_ || expanded_; }
  void appear();

  int handle(int event) override;

 protected:
  void draw() override;

 private:
  struct Block {
    std::string text;
    int y = 0;
    int h = 0;
  };

  void rebuild();
  void load_picture();
  void arrange();
  void expand();
  void round_corners();
  void start_motion();
  static void on_motion(void *self);
  double progress() const;

  Notification n_;
  const Handlers &handlers_;
  N_Image *icon_ = nullptr;  // belongs to the theme, or is one of the next two
  std::unique_ptr<N_RGB_Image> picture_;
  class N_Shared_Image *file_ = nullptr;
  N_Button *close_ = nullptr;
  std::vector<N_Button *> keys_;
  Block title_, body_;
  int text_x_ = 0, text_width_ = 0;
  bool expanded_ = false;
  bool inside_ = false;
  bool sliding_ = false;
  int height_from_ = 0, height_to_ = 0;
  double motion_start_ = 0;  // seconds on the monotonic clock
  bool moving_ = false;
};

}  // namespace nde
