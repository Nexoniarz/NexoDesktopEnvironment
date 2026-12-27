// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "window.hpp"

#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <utility>
#include <vector>

#include "i18n.hpp"
#include "places.hpp"

namespace nexo {

namespace {

constexpr int kWidth = 860, kHeight = 660, kLeastWidth = 700, kLeastHeight = 420;
constexpr int kNavWidth = 220, kGap = 12;

struct PageInfo {
  Page page;
  std::string_view name;
  std::vector<std::string> icons;  // the first that the icon theme has
};

const std::vector<PageInfo> &pages() {
  static const std::vector<PageInfo> kPages{
      {Page::Appearance, "appearance", {"preferences-desktop-theme-symbolic", "preferences-color-symbolic",
                                        "applications-graphics-symbolic"}},
      {Page::Background, "background", {"preferences-desktop-wallpaper-symbolic", "image-x-generic-symbolic"}},
      {Page::Network, "network", {"network-wireless-symbolic", "network-wired-symbolic"}},
      {Page::Bluetooth, "bluetooth", {"bluetooth-symbolic", "bluetooth-active-symbolic"}},
      {Page::Sound, "sound", {"audio-volume-high-symbolic"}},
      {Page::NightLight, "night-light", {"night-light-symbolic", "weather-clear-night-symbolic"}},
      {Page::Notifications, "notifications",
       {"preferences-system-notifications-symbolic", "notification-symbolic", "mail-unread-symbolic"}},
      {Page::About, "about", {"help-about-symbolic", "dialog-information-symbolic"}}};
  return kPages;
}

std::string page_label(Page page) {
  switch (page) {
    case Page::Appearance: return _("Appearance");
    case Page::Background: return _("Background");
    case Page::Network: return _("Network");
    case Page::Bluetooth: return _("Bluetooth");
    case Page::Sound: return _("Sound");
    case Page::NightLight: return _("Night light");
    case Page::Notifications: return _("Notifications");
    case Page::About: return _("About");
  }
  return {};
}

}  // namespace

Page page_by_name(std::string_view name) {
  const auto it = std::ranges::find(pages(), name, &PageInfo::name);
  return it == pages().end() ? pages().front().page : it->page;
}

SettingsWindow::SettingsWindow(Page page)
    : N_Double_Window(kWidth, kHeight),
      network_([this] { refresh(); }),
      bluetooth_([this] { refresh(); }),
      sound_([this] { refresh(); }),
      settings_([this] { refresh(); }),
      networks_(network_, [this] { fill(); }, nullptr),
      page_(page) {
  copy_label(_("Settings"));
  xclass("nexo-settings");
  places_ = new Places(kGap, kGap, kNavWidth, kHeight - 2 * kGap,
                       [this](int chosen) { show_page(pages()[static_cast<std::size_t>(chosen)].page); });
  for (const PageInfo &info : pages()) places_->add_place(page_label(info.page), info.icons);
  places_->choose(static_cast<int>(std::ranges::find(pages(), page, &PageInfo::page) - pages().begin()));
  page_group_ = new N_Scroll(kNavWidth + 2 * kGap, 0, kWidth - kNavWidth - 2 * kGap, kHeight);
  page_group_->type(N_Scroll::VERTICAL);
  page_group_->end();
  end();
  resizable(page_group_);
  size_range(kLeastWidth, kLeastHeight);
  ready_ = true;
  fill();
}

SettingsWindow::~SettingsWindow() { Ntk::remove_timeout(on_fill, this); }

int SettingsWindow::left() const { return page_group_->x() + 2 * kGap; }

int SettingsWindow::room() const {
  constexpr int kWidest = 640, kBar = 16;  // longer lines are hard to follow
  return std::min(page_group_->w() - 4 * kGap - kBar, kWidest);
}

void SettingsWindow::resize(int x, int y, int w, int h) {
  const bool other = w != this->w() || h != this->h();
  N_Double_Window::resize(x, y, w, h);
  if (!other) return;
  // The parts have places for a width. Once, after the last of many sizes.
  constexpr double kSoon = 0.03;
  Ntk::remove_timeout(on_fill, this);
  Ntk::add_timeout(kSoon, on_fill, this);
}

int SettingsWindow::handle(int event) {
  const int used = N_Double_Window::handle(event);
  if (event == NTK_RELEASE && fill_later_ && !networks_.asking()) fill();
  return used;
}

void SettingsWindow::refresh() {
  if (!ready_) return;
  // Not under the user's fingers: a held slider, or a password half typed.
  if (Ntk::pushed() || networks_.asking()) {
    fill_later_ = true;
    return;
  }
  // Together with what else has changed, and never while a member is still being made.
  Ntk::remove_timeout(on_fill, this);
  Ntk::add_timeout(0, on_fill, this);
}

void SettingsWindow::on_fill(void *self) { static_cast<SettingsWindow *>(self)->fill(); }

void SettingsWindow::show_page(Page page) {
  page_ = page;
  networks_.stop_asking();
  scanned_ = false;
  page_group_->scroll_to(0, 0);
  fill();
}

void SettingsWindow::fill() {
  fill_later_ = false;
  Ntk::remove_timeout(on_fill, this);
  const int scrolled = page_group_->yposition();
  const int list = nde::list_position(*page_group_);
  const int focus = Ntk::focus() && Ntk::focus()->parent() == page_group_
                        ? page_group_->find(Ntk::focus()) : -1;
  page_group_->scroll_to(0, 0);
  // Later: one of them may have called us. The scrollbars are children too.
  for (int i = page_group_->children() - 1; i >= 0; --i) {
    N_Widget *old = page_group_->child(i);
    if (old == &page_group_->scrollbar || old == &page_group_->hscrollbar) continue;
    page_group_->remove(old);
    Ntk::delete_widget(old);
  }
  N_Group *before = N_Group::current();
  page_group_->begin();
  y_ = page_group_->y() + 2 * kGap;
  list_scrolled_ = list;
  switch (page_) {
    case Page::Appearance: fill_appearance(); break;
    case Page::Background: fill_background(); break;
    case Page::Network: fill_network(); break;
    case Page::Bluetooth: fill_bluetooth(); break;
    case Page::Sound: fill_sound(); break;
    case Page::NightLight: fill_night_light(); break;
    case Page::Notifications: fill_notifications(); break;
    case Page::About: fill_about(); break;
  }
  page_group_->end();
  N_Group::current(before);
  page_group_->scroll_to(0, std::clamp(scrolled, 0, std::max(y_ - page_group_->y() - page_group_->h(), 0)));
  if (!networks_.asking() && focus >= 0 && focus < page_group_->children())
    page_group_->child(focus)->take_focus();
  redraw();
}

}  // namespace nexo
