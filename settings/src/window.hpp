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

#include "device_lists.hpp"
#include "settings_client.hpp"
#include "wallpaper.hpp"

class N_Scroll;

namespace nexo {

class Places;

enum class Page { Appearance, Background, Network, Bluetooth, Sound, NightLight, Notifications, About };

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

  void add_title(const std::string &text);
  void add_text(const std::string &text, int lines = 1);
  void add_switch(const std::string &text, bool on, std::function<void(bool)> changed);
  void add_setting_switch(const std::string &text, const char *setting);
  struct Range {
    int from, to, step;
  };
  void add_slider(const std::string &text, Range range, int value,
                  std::function<std::string(int)> shown, std::function<void(int)> moved);
  void add_heading(const std::string &text);
  void add_preview();
  bool has_settings();  // says so on the page when there are none
  int left() const;
  int room() const;     // the width for the parts

  bool ready_ = false;  // first: the sources below may already report while they are made
  nde::Network network_;
  nde::Bluetooth bluetooth_;
  nde::Sound sound_;
  nde::SettingsClient settings_;
  nde::NetworkRows networks_;
  nde::WallpaperStyle style_;  // what the background page shows
  nde::WallpaperStyle preview_style_;
  nde::Wallpaper preview_;
  int preview_width_ = 0;

  Page page_;
  Places *places_;
  N_Scroll *page_group_;
  int y_ = 0;  // where the next part goes
  int list_scrolled_ = 0;
  bool fill_later_ = false, scanned_ = false;
};

// "night-light" and so on, as in --page; the first page for others.
Page page_by_name(std::string_view name);

}  // namespace nexo
