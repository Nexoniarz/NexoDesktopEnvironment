// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What lies on the taskbar.
#pragma once

#include <NTK/N_Button.H>
#include <NTK/N_RGB_Image.H>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apps.hpp"
#include "place.hpp"
#include "quick_panel.hpp"
#include "tasks.hpp"

namespace nde {

class WeatherSource;

// Four tiles, as on the start screen it is for.
class StartButton : public N_Button {
 public:
  using N_Button::N_Button;

 protected:
  void draw() override;
};

// With a light while there are notifications that nobody has looked at.
class ClockButton : public N_Button {
 public:
  using N_Button::N_Button;
  bool light(bool on);  // whether that changed something
  // Above the text then, not at its side, where a standing bar has no room.
  void standing(bool on) { standing_ = on; }
  int room_for_light() const;  // that it needs beside the text

 protected:
  void draw() override;

 private:
  static constexpr int kLight = 8, kFromEdge = 4;
  bool light_ = false, standing_ = false;
};

// Symbols one after the other, some with a text.
class SignsButton : public N_Button {
 public:
  SignsButton();

  void vertical(bool on) { vertical_ = on; }
  int wanted_length() const;  // along the bar

 protected:
  void draw() override;
  void clear() { signs_.clear(); }
  void add(N_Image *icon, std::string text);  // the icon is kept by find_icon()
  bool empty() const { return signs_.empty(); }

  static constexpr int kIcon = 18;

 private:
  static constexpr int kSpace = 8, kTextGap = 4, kLine = 16;
  struct Sign {
    N_Image *icon;
    std::string text;
  };
  int length(const Sign &sign) const;
  int text_width(const std::string &text) const;

  std::vector<Sign> signs_;
  bool vertical_ = false;
};

// The network and the sound as they are, and the way to the quick settings.
class StatusButton : public SignsButton {
 public:
  explicit StatusButton(std::function<Sources *()> sources);
  void refresh();
  int handle(int event) override;

 private:
  std::function<Sources *()> sources_;
};

class WeatherButton : public SignsButton {
 public:
  // False if there is nothing to show.
  bool refresh(const WeatherSource &source, bool fahrenheit);
};

// One program: pinned, running, or both.
class TaskButton : public N_Button {
 public:
  explicit TaskButton(std::string id);

  void set(const App *app, std::vector<Task> tasks, xcb_window_t active, Tasks &source, int icon_size,
           Side edge);
  int handle(int event) override;

  const std::string key;
  std::string app_id;  // empty: no .desktop file tells about it
  std::string title;
  std::vector<Task> windows;
  bool is_active = false, attention = false;
  bool pinned = false;
  std::function<void(bool)> hovered;       // the pointer comes, or goes
  std::function<void()> dragged, dropped;  // the pointer moves it; it is let go

 protected:
  void draw() override;

 private:
  void load_icon(const App *app, Tasks &source);

  std::unique_ptr<N_RGB_Image> picture_;
  int size_ = 0;
  Side edge_ = Side::Bottom;
  int pushed_x_ = 0, pushed_y_ = 0;
  bool is_dragged_ = false;
};

}  // namespace nde
