// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "window.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "fit.hpp"
#include "i18n.hpp"
#include "network_dialogs.hpp"

namespace nexo {

namespace {

constexpr int kWidth = 880, kHeight = 720, kLeastWidth = 700, kLeastHeight = 420;
constexpr int kNavWidth = 220, kWidestNav = 320, kGap = 12;

enum class Section { Personal, Hardware, System };

struct PageInfo {
  Page page;
  Section section;
  std::string_view name;
  std::vector<std::string> icons;  // the first that the icon theme has
};

const std::vector<PageInfo> &pages() {
  using enum Section;
  static const std::vector<PageInfo> kPages{
      {Page::Appearance, Personal, "appearance", {"preferences-desktop-appearance-symbolic", "preferences-desktop-theme-symbolic",
                                                  "preferences-color-symbolic", "applications-graphics-symbolic"}},
      {Page::Background, Personal, "background", {"preferences-desktop-wallpaper-symbolic", "image-x-generic-symbolic"}},
      {Page::Taskbar, Personal, "taskbar", {"desktop-panel-symbolic", "user-desktop-symbolic", "view-continuous-symbolic"}},
      {Page::Weather, Personal, "weather", {"weather-few-clouds-symbolic", "weather-clear-symbolic"}},
      {Page::Windows, Personal, "windows", {"focus-windows-symbolic", "preferences-system-windows-symbolic",
                                            "window-restore-symbolic", "view-grid-symbolic"}},
      {Page::Notifications, Personal, "notifications",
       {"preferences-system-notifications-symbolic", "notification-symbolic", "mail-unread-symbolic"}},
      {Page::Screenshots, Personal, "screenshots", {"applets-screenshooter-symbolic", "camera-photo-symbolic"}},
      {Page::Screensaver, Personal, "screensaver", {"preferences-desktop-screensaver-symbolic", "video-display-symbolic"}},
      {Page::Lock, Personal, "lock", {"system-lock-screen-symbolic", "changes-prevent-symbolic"}},
      {Page::Clipboard, Personal, "clipboard", {"edit-paste-symbolic", "edit-copy-symbolic", "folder-documents-symbolic"}},
      {Page::Displays, Hardware, "displays", {"video-display-symbolic"}},
      {Page::NightLight, Hardware, "night-light", {"night-light-symbolic", "weather-clear-night-symbolic"}},
      {Page::Sound, Hardware, "sound", {"audio-volume-high-symbolic"}},
      {Page::Mouse, Hardware, "mouse", {"input-mouse-symbolic"}},
      {Page::Keyboard, Hardware, "keyboard", {"input-keyboard-symbolic"}},
      {Page::Controllers, Hardware, "controllers", {"input-gaming-symbolic", "applications-games-symbolic"}},
      {Page::Devices, Hardware, "devices", {"battery-symbolic", "battery-full-symbolic", "input-gaming-symbolic"}},
      {Page::Network, Hardware, "network", {"network-wireless-symbolic", "network-wired-symbolic"}},
      {Page::Bluetooth, Hardware, "bluetooth", {"bluetooth-symbolic", "bluetooth-active-symbolic"}},
      {Page::Shortcuts, Hardware, "shortcuts", {"preferences-desktop-keyboard-shortcuts-symbolic", "input-keyboard-symbolic"}},
      {Page::Printers, Hardware, "printers", {"printer-symbolic", "document-print-symbolic"}},
      {Page::Accounts, System, "accounts", {"system-users-symbolic", "avatar-default-symbolic"}},
      {Page::Power, System, "power", {"preferences-system-power-symbolic", "battery-good-symbolic", "system-shutdown-symbolic"}},
      {Page::DateTime, System, "date-time", {"preferences-system-time-symbolic", "x-office-calendar-symbolic", "alarm-symbolic"}},
      {Page::DefaultApps, System, "default-apps",
       {"preferences-desktop-apps-symbolic", "application-x-executable-symbolic", "view-app-grid-symbolic"}},
      {Page::Startup, System, "startup", {"system-run-symbolic", "media-playback-start-symbolic"}},
      {Page::About, System, "about", {"help-about-symbolic", "dialog-information-symbolic"}}};
  return kPages;
}

std::string section_label(Section section) {
  switch (section) {
    case Section::Personal: return _("Personal");
    case Section::Hardware: return _("Hardware");
    case Section::System: return _("System");
  }
  return {};
}

std::string page_label(Page page) {
  switch (page) {
    case Page::Accounts: return _("Accounts");
    case Page::Appearance: return _("Appearance");
    case Page::Background: return _("Background");
    case Page::Taskbar: return _("Taskbar");
    case Page::Weather: return _("Weather");
    case Page::Windows: return _("Windows");
    case Page::Notifications: return _("Notifications");
    case Page::Screenshots: return _("Screenshots");
    case Page::Screensaver: return _("Screensaver");
    case Page::Lock: return _("Lock screen");
    case Page::Clipboard: return _("Clipboard");
    case Page::Displays: return _("Displays");
    case Page::NightLight: return _("Night light");
    case Page::Sound: return _("Sound");
    case Page::Mouse: return _("Mouse and touchpad");
    case Page::Keyboard: return _("Keyboard");
    case Page::Controllers: return _("Controllers");
    case Page::Devices: return _("Devices");
    case Page::Network: return _("Network");
    case Page::Bluetooth: return _("Bluetooth");
    case Page::Shortcuts: return _("Shortcuts");
    case Page::Printers: return _("Printers");
    case Page::Power: return _("Power");
    case Page::DateTime: return _("Date and time");
    case Page::DefaultApps: return _("Default programs");
    case Page::Startup: return _("Startup");
    case Page::About: return _("About");
    case Page::Quick: return _("Quick settings");
    case Page::Music: return _("Music");
    case Page::StartPrograms: return _("Programs");
    case Page::OpenWindows: return _("Open windows");
    case Page::Pictures: return _("Screenshots");
    case Page::Performance: return _("Performance");
    case Page::Session: return _("Leave");
  }
  return {};
}

}  // namespace

Page page_by_name(std::string_view name) {
  const auto it = std::ranges::find(pages(), name, &PageInfo::name);
  return it == pages().end() ? pages().front().page : it->page;
}

std::vector<PlaceGroup> overlay_groups(bool with_music) {
  const auto place = [](Page page, std::vector<std::string> icons) { return Place{page, page_label(page), std::move(icons)}; };
  PlaceGroup settings{_("Settings"), {"emblem-system-symbolic", "preferences-system-symbolic"},
                      {place(Page::Quick, {"preferences-other-symbolic", "emblem-system-symbolic", "preferences-system-symbolic"})}};
  // First what a controller and a game have to do with.
  constexpr std::array kFirst{Page::Controllers, Page::Sound, Page::Displays, Page::Bluetooth, Page::Network};
  const auto add = [&](const PageInfo &info) { settings.places.push_back(place(info.page, info.icons)); };
  for (const Page page : kFirst) add(*std::ranges::find(pages(), page, &PageInfo::page));
  for (const PageInfo &info : pages())
    if (std::ranges::find(kFirst, info.page) == kFirst.end() && info.page != Page::About) add(info);

  // TRANSLATORS: in the overlay: music, programs to start, open windows, pictures of the screen
  PlaceGroup functions{_("Functions"), {"view-app-grid-symbolic", "applications-system-symbolic"}, {}};
  if (with_music) functions.places.push_back(place(Page::Music, {"folder-music-symbolic", "audio-x-generic-symbolic"}));
  functions.places.push_back(place(Page::StartPrograms, {"view-app-grid-symbolic", "application-x-executable-symbolic"}));
  functions.places.push_back(place(Page::OpenWindows, {"focus-windows-symbolic", "preferences-system-windows-symbolic", "window-symbolic"}));
  functions.places.push_back(place(Page::Pictures, {"camera-photo-symbolic"}));

  PlaceGroup others{_("Other"), {"view-more-symbolic", "help-about-symbolic"}, {}};
  others.places.push_back(place(Page::Performance, {"utilities-system-monitor-symbolic", "power-profile-performance-symbolic"}));
  others.places.push_back(place(Page::About, {"help-about-symbolic", "dialog-information-symbolic"}));
  others.places.push_back(place(Page::Session, {"system-shutdown-symbolic"}));
  return {std::move(settings), std::move(functions), std::move(others)};
}

SettingsWindow::SettingsWindow(Page page, std::string program, bool embedded)
    : N_Double_Window(kWidth, kHeight),
      embedded_(embedded),
      page_(page),
      network_([this] { refresh(); }),
      bluetooth_([this] { refresh(); }),
      pairing_([this] { refresh(); }),
      sound_([this] { if (page_ == Page::Sound || page_ == Page::Devices || page_ == Page::Quick) refresh(); }),
      batteries_([this] { if (page_ == Page::Devices || page_ == Page::Power || page_ == Page::Controllers) refresh(); }),
      camera_([this] { if (page_ == Page::Devices) refresh(); }),
      settings_([this] { refresh(); }),
      accounts_([this] { if (page_ == Page::Accounts) refresh(); }),
      thumbnails_([this] { if (page_ == Page::Background) page_group_->redraw(); }),
      networks_(network_, [this] { fill(); },
                [this](const nde::WifiNetwork &known) {
                  const nde::WifiNetwork network = known;  // the list changes while the window is open
                  if (const auto login = ask_wifi_login(&network)) network_.join(*login);
                }),
      vpns_(network_, [this] { fill(); }),
      program_(std::move(program)) {
  copy_label(_("Settings"));
  xclass("nexo-settings");
  places_ = new nde::SideList(kGap, kGap, kNavWidth, kHeight - 2 * kGap,
                       [this](int chosen) { show_page(pages()[static_cast<std::size_t>(chosen)].page); });
  const Section *section = nullptr;
  for (const PageInfo &info : pages()) {
    if (!section || *section != info.section) places_->add_heading(section_label(info.section));
    section = &info.section;
    places_->add_place(page_label(info.page), info.icons);
  }
  places_->choose(static_cast<int>(std::ranges::find(pages(), page, &PageInfo::page) - pages().begin()));
  page_group_ = new N_Scroll(kNavWidth + 2 * kGap, 0, kWidth - kNavWidth - 2 * kGap, kHeight);
  page_group_->type(N_Scroll::VERTICAL);
  page_group_->end();
  end();
  resizable(page_group_);
  size_range(kLeastWidth, kLeastHeight);
  if (embedded_) {
    places_->hide();
    page_group_->resize(0, 0, w(), h());
    players_ = std::make_unique<nde::Players>([this] { if (page_ == Page::Music) refresh(); });
  } else {
    nde::fit_to_screen(*this);
  }
  ready_ = true;
  if (page_ == Page::DefaultApps || page_ == Page::Startup || page_ == Page::Notifications) load_apps();
  ask_for_page();
  fill();
}

void SettingsWindow::ask_for_file(nde::FileQuestion question, std::function<void(const std::string &)> then) {
  question.parent = nde::id_of(*top_window());
  file_window_ = nde::ask_for_files(question, [this, then = std::move(then)](const nde::FileAnswer &answer, bool worked) {
    const auto old = std::move(file_window_);  // `then` may ask again
    if (!worked) n_alert("%s", _("The file manager can't be started."));
    else if (!answer.files.empty()) then(answer.files[0].string());
  });
}

SettingsWindow::~SettingsWindow() {
  Ntk::remove_timeout(on_fill, this);
  Ntk::remove_timeout(on_second, this);
  Ntk::remove_timeout(on_played, this);
  Ntk::remove_timeout(on_measure, this);
  // Closed without an answer: nobody may be able to see anything.
  if (seconds_left_ > 0) displays_.apply(before_);
}

// The names are as long as the language makes them, and as wide as the font of the style.
void SettingsWindow::fit_places() {
  if (embedded_) return;
  const int width = std::clamp(places_->wanted_width(), kNavWidth, kWidestNav);
  if (width == places_->w()) return;
  places_->size(width, places_->h());
  const int x = width + 2 * kGap;
  page_group_->resize(x, 0, w() - x, h());
  init_sizes();
}

int SettingsWindow::left() const {
  return embedded_ ? page_group_->x() + (page_group_->w() - room()) / 2 : page_group_->x() + 2 * kGap;
}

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

void SettingsWindow::take_keyboard() {
  for (int i = 0; i < page_group_->children(); ++i) {
    N_Widget *part = page_group_->child(i);
    if (part != &page_group_->scrollbar && part != &page_group_->hscrollbar && part->take_focus()) return;
  }
}

int SettingsWindow::handle(int event) {
  if (!keys_for_.empty() && (event == NTK_KEYBOARD || event == NTK_SHORTCUT)) {
    if (event == NTK_KEYBOARD) catch_event();
    return 1;
  }
  const int used = N_Double_Window::handle(event);
  if (event == NTK_RELEASE && fill_later_ && !asking()) fill();
  return used;
}

void SettingsWindow::refresh() {
  if (!ready_) return;
  // Not while a password is half typed.
  if (asking()) {
    fill_later_ = true;
    return;
  }
  // Together with what else has changed, and never while a member is still being made.
  Ntk::remove_timeout(on_fill, this);
  Ntk::add_timeout(0, on_fill, this);
}

void SettingsWindow::on_fill(void *self) {
  // Not under the user's fingers, such as a held slider. Whoever is held gets the release and we
  // don't hear of it, so look again.
  constexpr double kSoon = 0.03;
  if (Ntk::pushed()) Ntk::repeat_timeout(kSoon, on_fill, self);
  else static_cast<SettingsWindow *>(self)->fill();
}

void SettingsWindow::show_page(Page page) {
  if (page_ == Page::Bluetooth && page != page_) {
    bluetooth_.search(false);
    pairing_.cancel();
  }
  page_ = page;
  leaving_ = -1;
  program_group_.clear();
  pad_devices_.reset();  // the page opens them again
  themes_read_ = gallery_read_ = false;  // there may be more by now
  networks_.stop_asking();
  vpns_.stop_asking();
  network_trouble_.clear();
  stop_catching();
  asked_.reset();
  page_trouble_.clear();
  choosing_face_ = false;
  ask_for_page();
  scanned_ = false;
  if (page == Page::DefaultApps || page == Page::Startup || page == Page::Notifications) load_apps();
  page_group_->scroll_to(0, 0);
  fill();
}

void SettingsWindow::fill() {
  fill_later_ = false;
  Ntk::remove_timeout(on_fill, this);
  fit_places();  // another style may have another font
  const int scrolled = page_group_->yposition();
  const int list = nde::list_position(*page_group_);
  const int focus = Ntk::focus() && Ntk::focus()->parent() == page_group_
                        ? page_group_->find(Ntk::focus()) : -1;
  page_group_->scroll_to(0, 0);
  pad_heard_ = nullptr;
  played_ = nullptr;
  Ntk::remove_timeout(on_played, this);
  // Later: one of them may have called us. The scrollbars are children too.
  for (int i = page_group_->children() - 1; i >= 0; --i) {
    N_Widget *old = page_group_->child(i);
    if (old == &page_group_->scrollbar || old == &page_group_->hscrollbar) continue;
    page_group_->remove(old);
    Ntk::delete_widget(old);
  }
  N_Group *before = N_Group::current();
  page_group_->begin();
  // The margin is a part of the page: N_Scroll counts from the first member, and the page would
  // go up by the margin each time it is filled.
  new N_Box(page_group_->x(), page_group_->y(), 1, 2 * kGap);
  y_ = page_group_->y() + 2 * kGap;
  list_scrolled_ = list;
  switch (page_) {
    case Page::Accounts: fill_accounts(); break;
    case Page::Appearance: fill_appearance(); break;
    case Page::Background: fill_background(); break;
    case Page::Network: fill_network(); break;
    case Page::Bluetooth: fill_bluetooth(); break;
    case Page::Sound: fill_sound(); break;
    case Page::NightLight: fill_night_light(); break;
    case Page::Notifications: fill_notifications(); break;
    case Page::Screenshots: fill_screenshots(); break;
    case Page::Screensaver: fill_screensaver(); break;
    case Page::Lock: fill_lock(); break;
    case Page::Clipboard: fill_clipboard(); break;
    case Page::About: fill_about(); break;
    case Page::Quick: fill_quick(); break;
    case Page::Music: fill_music(); break;
    case Page::Session: fill_session(); break;
    case Page::StartPrograms: fill_start_programs(); break;
    case Page::OpenWindows: fill_open_windows(); break;
    case Page::Pictures: fill_pictures(); break;
    case Page::Performance: fill_performance(); break;
    case Page::Taskbar: fill_taskbar(); break;
    case Page::Weather: fill_weather(); break;
    case Page::Windows: fill_windows(); break;
    case Page::Shortcuts: fill_shortcuts(); break;
    case Page::Printers: fill_printers(); break;
    case Page::Power: fill_power(); break;
    case Page::DateTime: fill_date_time(); break;
    case Page::DefaultApps: fill_default_apps(); break;
    case Page::Startup: fill_startup(); break;
    case Page::Displays: fill_displays(); break;
    case Page::Mouse: fill_mouse(); break;
    case Page::Keyboard: fill_keyboard(); break;
    case Page::Controllers: fill_controllers(); break;
    case Page::Devices: fill_devices(); break;
  }
  // So is the one at the end, or the last row would stand at the edge of the window.
  new N_Box(page_group_->x(), y_, 1, kGap);
  y_ += kGap;
  page_group_->end();
  N_Group::current(before);
  if (std::exchange(from_first_, false)) take_keyboard();
  else if (!asking() && focus >= 0 && focus < page_group_->children())
    page_group_->child(focus)->take_focus();
  // Last: what gets the keyboard is scrolled to, and the user may be somewhere else.
  page_group_->scroll_to(0, std::clamp(scrolled, 0, std::max(y_ - page_group_->y() - page_group_->h(), 0)));
  redraw();
}

}  // namespace nexo
