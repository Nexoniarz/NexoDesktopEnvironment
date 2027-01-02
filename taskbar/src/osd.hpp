// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What has just changed, in a pill at the bottom of the screen: how loud it is
// now, or that something was connected. It goes by itself.
#pragma once

#include <NTK/N_Shell_Window.H>

#include <deque>
#include <string>

class N_Image;

namespace nde {

class Osd : public N_Shell_Window {
 public:
  Osd();
  ~Osd() override;

  // At once, instead of what is there; texts that wait come afterwards.
  void show_level(N_Image *icon, int percent, bool off);
  // After the ones before it, each for a moment. The icon is kept by find_icon().
  void show_text(N_Image *icon, const std::string &text);

 protected:
  void draw() override;

 private:
  struct Text {
    N_Image *icon;
    std::string text;
  };
  void present(int width, double seconds);
  void next();
  void draw_level() const;
  int icon_room() const;  // with the gap beside it
  static void on_end(void *self);

  std::deque<Text> waiting_;
  std::string text_;  // empty: it shows a level
  N_Image *icon_ = nullptr;
  int percent_ = 0;
  bool off_ = false;
};

}  // namespace nde
