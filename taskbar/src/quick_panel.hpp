// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The quick settings: a panel at the right edge with what one changes many
// times a day. The rest is in the settings program.
#pragma once

#include <NTK/N_Popover.H>

#include <functional>
#include <string>

#include "bluetooth.hpp"
#include "brightness.hpp"
#include "network.hpp"
#include "settings_client.hpp"
#include "sound.hpp"

namespace nde {

class Menu;

// Where the panel's values come from, for the panel and the bar's icons.
struct Sources {
  explicit Sources(const std::function<void()> &changed)
      : network(changed), bluetooth(changed), sound(changed), settings(changed) {}

  Network network;
  Bluetooth bluetooth;
  Sound sound;
  Brightness brightness;
  SettingsClient settings;
};

// The names of icons for what is the case now.
std::string network_icon(const Network &network);
std::string sound_icon(const Sound::State &sound);
std::string network_text(const Network &network);

class QuickPanel : public N_Popover {
 public:
  struct Host {
    // Opens the settings program on a page such as "network"; empty without one.
    std::function<void(const std::string &page)> open_settings;
    std::function<void(Menu &)> add_power;
  };

  QuickPanel(Sources &sources, Host host);
  ~QuickPanel() override;

  void toggle(N_Widget &anchor);
  void refresh();  // a source has changed, or the clock
  int handle(int event) override;
  void hide() override;

 private:
  enum class Page { Main, Networks, Devices };
  struct Row;

  void fill();
  void fill_main();
  void fill_networks();
  void fill_devices();
  void show_page(Page page);
  int add_title(const std::string &text);  // with the way back; returns what is below
  void add_sliders(int bottom);
  void add_rows(int top, const std::vector<Row> &rows);
  void add_footer();
  void press_network(const WifiNetwork &network);
  void slide();
  static void on_slide(void *self);

  Sources &sources_;
  Host host_;
  Page page_ = Page::Main;
  std::string asking_;     // the network whose password is being typed
  int scrolled_ = 0;
  int target_x_ = 0;
  bool fill_later_ = false;
};

}  // namespace nde
