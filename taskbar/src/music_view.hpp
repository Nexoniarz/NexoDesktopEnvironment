// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What plays, on the taskbar: its title with a line for how far it is, and the
// window with its cover and the keys.
#pragma once

#include <NTK/N_Button.H>
#include <NTK/N_Popover.H>

#include <chrono>
#include <functional>
#include <optional>
#include <string>

#include "players.hpp"
#include "thumbnails.hpp"

class N_Box;
class N_Slider;

namespace nde {

// A click is for whoever has on(); drawn along, or with the wheel, it winds.
class MusicButton : public N_Button {
 public:
  explicit MusicButton(std::function<Players *()> players);
  ~MusicButton() override;

  bool refresh();  // false if there is nothing to show
  void vertical(bool on) { vertical_ = on; }
  int wanted_length() const;  // along the bar
  int handle(int event) override;

 protected:
  void draw() override;

 private:
  static void on_second(void *self);
  double part() const;  // of the piece, where the pointer is
  const Player *player() const;

  std::function<Players *()> players_;
  std::string title_;
  bool vertical_ = false;
  int pushed_at_ = 0;
  std::optional<double> winding_;  // to there, while it is drawn
};

class MusicView : public N_Popover {
 public:
  explicit MusicView(Players &players);
  ~MusicView() override;

  void refresh();
  void hide() override;

 private:
  class Cover;
  static void on_second(void *self);
  void show_time();

  Players &players_;
  Thumbnails covers_;
  Cover *cover_;
  N_Box *title_, *artist_, *album_, *at_, *length_;
  N_Slider *line_;
  N_Button *previous_, *play_, *next_;
};

}  // namespace nde
