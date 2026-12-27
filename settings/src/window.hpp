// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The settings of the desktop: places on the left, the page on the right.
// Everything goes through nexo-settingsd or the system's own services, so the
// quick settings panel and this window always show the same.
#pragma once

#include <NTK/N_Double_Window.H>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "apps.hpp"
#include "batteries.hpp"
#include "camera.hpp"
#include "device_lists.hpp"
#include "displays.hpp"
#include "settings_client.hpp"
#include "wallpaper.hpp"

class N_Button;
class N_Scroll;

namespace nexo {

class Places;

enum class Page {
  Appearance, Background, Windows, Notifications,
  Displays, NightLight, Sound, Mouse, Keyboard, Devices, Network, Bluetooth,
  DefaultApps, Startup, About
};

class SettingsWindow : public N_Double_Window {
 public:
  explicit SettingsWindow(Page page);
  ~SettingsWindow() override;

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 private:
  void refresh();  // a source has changed
  void show_page(Page page);
  void fill();
  static void on_fill(void *self);

  // The pages; each adds its parts from the top (in pages.cpp).
  void fill_appearance();
  void fill_background();
  void fill_network();
  void fill_bluetooth();
  void fill_sound();
  void fill_night_light();
  void fill_notifications();
  void fill_about();
  void fill_windows();  // these are in system_pages.cpp
  void fill_default_apps();
  void fill_startup();
  void fill_displays();  // and these in hardware_pages.cpp
  void fill_mouse();
  void fill_keyboard();
  void fill_devices();

  void add_microphone();
  void look_at_displays();
  void ask_about_displays();
  void add_display_choices(nde::Display &display);
  void try_displays();
  void keep_displays(bool keep);
  static void on_second(void *self);
  void load_apps();

  void add_title(const std::string &text);
  void add_text(const std::string &text, int lines = 1);
  void add_switch(const std::string &text, bool on, std::function<void(bool)> changed);
  void add_setting_switch(const std::string &text, const char *setting);
  struct Range {
    int from, to, step;
  };
  void add_slider(const std::string &text, Range range, int value,
                  std::function<std::string(int)> shown, std::function<void(int)> moved);
  // A line with a list to choose from; `current` is -1 for none of them.
  void add_menu(const std::string &text, const std::vector<std::string> &names, int current,
                std::function<void(int)> chosen);
  N_Button *add_key(const std::string &text, int x);  // beside others; y_ stays
  void add_setting_slider(const std::string &text, const char *setting, Range range,
                          std::function<std::string(int)> shown);
  void add_heading(const std::string &text);
  void add_preview();
  bool has_settings();  // says so on the page when there are none
  int left() const;
  int room() const;     // the width for the parts

  Page page_;           // these two first:
  bool ready_ = false;  // the sources below may already report while they are made
  nde::Network network_;
  nde::Bluetooth bluetooth_;
  nde::Sound sound_;
  nde::Batteries batteries_;
  nde::Camera camera_;
  nde::SettingsClient settings_;
  nde::NetworkRows networks_;
  nde::WallpaperStyle style_;  // what the background page shows
  nde::WallpaperStyle preview_style_;
  nde::Wallpaper preview_;
  int preview_width_ = 0;

  nde::Displays displays_;
  std::string displays_seen_;            // as they were when `wanted_` was made of them
  std::vector<nde::Display> wanted_;     // what the page shows
  std::vector<nde::Display> before_;     // to go back to
  std::size_t display_ = 0;              // the one that is being changed
  int seconds_left_ = 0;                 // to say that the new ones are fine
  bool refused_ = false;

  nde::Apps apps_;  // loaded for the pages that need them

  Places *places_;
  N_Scroll *page_group_;
  int y_ = 0;  // where the next part goes
  int list_scrolled_ = 0;
  bool fill_later_ = false, scanned_ = false;
};

// "night-light" and so on, as in --page; the first page for others.
Page page_by_name(std::string_view name);

}  // namespace nexo
