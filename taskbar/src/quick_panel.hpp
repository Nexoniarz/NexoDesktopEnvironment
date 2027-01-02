// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The quick settings: a panel at the right edge with what one changes many
// times a day. The rest is in the settings program.
#pragma once

#include <NTK/N_Popover.H>

#include <functional>
#include <string>

#include "batteries.hpp"
#include "brightness.hpp"
#include "camera.hpp"
#include "device_lists.hpp"
#include "place.hpp"
#include "settings_client.hpp"

namespace nde {

class Menu;

// Where the panel's values come from, for the panel and the bar's icons.
struct Sources {
  Sources(const std::function<void()> &changed, Bluetooth::Lost lost)
      : network(changed), bluetooth(changed, std::move(lost)), sound(changed, true), batteries(changed), camera(changed),
        settings(changed) {}

  Network network;
  Bluetooth bluetooth;
  Sound sound;
  Brightness brightness;
  Batteries batteries;
  Camera camera;
  SettingsClient settings;
};

class QuickPanel : public N_Popover {
 public:
  struct Host {
    // Opens the settings program on a page such as "network"; empty without one.
    std::function<void(const std::string &page)> open_settings;
    std::function<void(Menu &)> add_power;
  };

  QuickPanel(Sources &sources, Host host);
  ~QuickPanel() override;

  // `area` is what the bar at this edge of the screen leaves free.
  void toggle(N_Widget &anchor, const Rect &area, Side edge);
  void refresh();  // a source has changed, or the clock
  int handle(int event) override;
  void hide() override;

 private:
  enum class Page { Main, Networks, Devices };

  void fill();
  void fill_main();
  void fill_networks();
  void fill_devices();
  void show_page(Page page);
  int add_title(const std::string &text);  // with the way back; returns what is below
  int add_sliders(int y);  // returns what is below
  // One line: a key with the icon, how much of it, and its number.
  int add_slider(int y, const std::string &name, N_Image *icon, int value, std::function<void()> press, std::function<void(int)> moved);
  int add_programs(int y);  // a line that unfolds how loud each one is that plays
  int add_batteries(int y);
  void fit(int height);    // as high as that, if there is room
  void add_footer();
  int top() const { return at_top_ ? area_.y : area_.y + area_.h - h(); }
  void slide();
  static void on_slide(void *self);

  Sources &sources_;
  Host host_;
  Page page_ = Page::Main;
  bool programs_open_ = false;  // their levels are unfolded
  NetworkRows networks_;
  VpnRows vpns_;
  bool asking() const;  // for a password that is being typed
  void stop_asking();
  int scrolled_ = 0;
  int target_x_ = 0;
  Rect area_;              // where it can be
  bool at_top_ = false;    // it hangs from there, or else stands on the bottom
  bool from_left_ = false;  // or from the right
  bool fill_later_ = false;
};

}  // namespace nde
