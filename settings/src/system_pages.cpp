// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pages about windows and programs.
#include <NTK/N_Relief.H>
#include <NTK/N_Segmented.H>
#include <NTK/platform.H>

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>

#include "entries.hpp"
#include "i18n.hpp"
#include "lines.hpp"
#include "text.hpp"
#include "window.hpp"
#include "x11.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kGap = 12;
constexpr const char *kGeneral = "general";

void save_for_manager(const char *key, const std::string &value) {
  if (!nde::save_key(nde::config_file("nexowm.conf"), kGeneral, key, value)) {
    std::fprintf(stderr, "nexo-settings: cannot save nexowm.conf\n");
    return;
  }
  reload_manager();
}

int manager_number(const char *key, int otherwise) {
  const std::string text = nde::read_key(nde::config_file("nexowm.conf"), kGeneral, key).value_or("");
  int number = otherwise;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
  return error == std::errc() && end == text.data() + text.size() ? number : otherwise;
}

struct Use {
  std::string name;
  std::vector<std::string> types;  // the first decides who can do it
};

std::vector<Use> uses() {
  return {{_("Web"), {"x-scheme-handler/https", "x-scheme-handler/http", "text/html", "application/xhtml+xml"}},
          {_("E-mail"), {"x-scheme-handler/mailto"}},
          {_("Folders"), {"inode/directory"}},
          {_("Texts"), {"text/plain"}},
          {_("Documents"), {"application/pdf"}},
          {_("Pictures"), {"image/png", "image/jpeg", "image/webp", "image/gif", "image/bmp", "image/tiff"}},
          {_("Music"), {"audio/mpeg", "audio/flac", "audio/ogg", "audio/x-wav", "audio/mp4", "audio/x-vorbis+ogg"}},
          {_("Films"), {"video/mp4", "video/x-matroska", "video/webm", "video/x-msvideo", "video/quicktime"}},
          {_("Archives"), {"application/zip", "application/x-tar", "application/x-compressed-tar",
                           "application/x-7z-compressed", "application/x-xz-compressed-tar"}}};
}

std::vector<const nde::App *> by_name(std::vector<const nde::App *> apps) {
  std::ranges::sort(apps, {}, [](const nde::App *app) { return nde::lower(app->name); });
  return apps;
}

std::vector<std::string> names_of(const std::vector<const nde::App *> &apps) {
  std::vector<std::string> out;
  for (const nde::App *app : apps) out.push_back(nde::printable(app->name));
  return out;
}

std::vector<std::string> icons_of(const std::vector<const nde::App *> &apps) {
  std::vector<std::string> out;
  for (const nde::App *app : apps) out.push_back(app->icon);
  return out;
}

}  // namespace

void reload_manager() {
  const nde::X11 x;
  if (!x.ok()) return;
  x.ask(x.root(), x.atom("_NEXO_RELOAD"), {});
  // An answer means that the server has read it, before the connection closes.
  const nde::Reply<xcb_get_input_focus_reply_t> synced(
      xcb_get_input_focus_reply(x.conn(), xcb_get_input_focus(x.conn()), nullptr));
}

std::string window_manager_name() {
  const nde::X11 x;
  if (!x.ok()) return {};
  constexpr std::uint32_t kWindowType = 33;  // XA_WINDOW
  const auto check = x.values(x.root(), x.atom("_NET_SUPPORTING_WM_CHECK"), kWindowType, 1);
  return check.empty() ? std::string() : x.text(check[0], x.atom("_NET_WM_NAME"));
}

void SettingsWindow::load_apps() { apps_.load(nde::data_folders(), nde::AppContext::from_environment()); }

void SettingsWindow::add_shaking() {
  add_heading(_("Shaking a window by its title bar minimizes, and shaking it again brings back"));
  static constexpr std::array<const char *, 3> kWhich{"all", "monitor", "off"};
  auto *which = new N_Segmented(left(), y_, room(), kKey);
  for (const char *name : {_("All the others"), _("Those on the same monitor"), _("Nothing")}) which->add(name);
  const auto now = std::ranges::find(kWhich, nde::read_key(nde::config_file("nexowm.conf"), kGeneral, "shake"));
  which->value(now == kWhich.end() ? 0 : static_cast<int>(now - kWhich.begin()));
  which->on([which] {
    const auto at = static_cast<std::size_t>(which->value());
    if (at < kWhich.size()) save_for_manager("shake", kWhich[at]);
  });
  y_ += kKey + kGap;
  constexpr int kTurns = 4;  // as NexoWM has it without the file
  add_slider(_("How often it has to be moved there and back"), {2, 8, 1}, manager_number("shake-turns", kTurns),
             [](int turns) { return std::to_string(turns); },
             [](int turns) { save_for_manager("shake-turns", std::to_string(turns)); });
}

void SettingsWindow::fill_windows() {
  add_title(_("Windows"));
  if (window_manager_name() != "NexoWM")
    return add_text(_("These settings are for NexoWM, but another window manager runs."));
  add_heading(_("The keyboard goes to"));
  auto *focus = new N_Segmented(left(), y_, room(), kKey);
  focus->add(_("The window that is clicked"));
  focus->add(_("The window under the pointer"));
  focus->value(nde::read_key(nde::config_file("nexowm.conf"), kGeneral, "focus") == "sloppy" ? 1 : 0);
  focus->on([focus] { save_for_manager("focus", focus->value() == 1 ? "sloppy" : "click"); });
  y_ += kKey + 2 * kGap;
  add_heading(_("While a window is moved or resized"));
  auto *moving = new N_Segmented(left(), y_, room(), kKey);
  moving->add(_("It is shown with its content"));
  moving->add(_("Only an outline follows"));
  moving->value(nde::read_key(nde::config_file("nexowm.conf"), kGeneral, "moving") == "outline" ? 1 : 0);
  moving->on([moving] { save_for_manager("moving", moving->value() == 1 ? "outline" : "whole"); });
  y_ += kKey + 2 * kGap;
  add_shaking();
  constexpr int kWorkspaces = 4, kSnap = 12;  // what NexoWM has without the file
  add_slider(_("Workspaces"), {1, 10, 1}, manager_number("workspaces", kWorkspaces),
             [](int count) { return std::to_string(count); },
             [](int count) { save_for_manager("workspaces", std::to_string(count)); });
  add_slider(_("Windows stick to edges that are this near"), {0, 40, 1}, manager_number("snap-distance", kSnap),
             // TRANSLATORS: pixels
             [](int pixels) { return nde::format(_("%d px"), pixels); },
             [](int pixels) { save_for_manager("snap-distance", std::to_string(pixels)); });
}

void SettingsWindow::fill_screenshots() {
  add_title(_("Screenshots"));
  if (!has_settings()) return;
  add_heading(_("Show a picture in its window after it was taken"));
  static constexpr std::array<const char *, 3> kShow{"usual", "always", "never"};
  auto *show = new N_Segmented(left(), y_, room(), kKey);
  // TRANSLATORS: "Print" is the key
  for (const char *name : {_("Only with Print alone"), _("Always"), _("Never")}) show->add(name);
  show->value(static_cast<int>(std::ranges::find(kShow, settings_.text(nde::kScreenshotShow)) - kShow.begin()));
  show->on([this, show] {
    const auto at = static_cast<std::size_t>(show->value());
    if (at < kShow.size()) settings_.set(nde::kScreenshotShow, std::string(kShow[at]));
  });
  y_ += kKey + kGap;
  add_text(_("Without the window it goes into the folder with your pictures and to the clipboard at once. A click on the notification opens it."));
  y_ += kGap;
  add_setting_switch(_("A part of the screen can be changed before it is taken"), nde::kScreenshotAdjust);
  constexpr int kMost = 30;  // seconds
  add_setting_slider(_("Wait before"), nde::kScreenshotDelay, {0, kMost, 1}, [](int seconds) {
    return seconds == 0 ? std::string(_("At once")) : nde::format(ngettext("%d second", "%d seconds", static_cast<unsigned long>(seconds)), seconds);
  });
}

void SettingsWindow::fill_default_apps() {
  add_title(_("Default programs"));
  add_text(_("What opens links and files."));
  for (const Use &use : uses()) {
    std::vector<const nde::App *> able;
    for (const auto &[id, app] : apps_.all())
      if (app.listed && app.for_us && std::ranges::find(app.types, use.types.front()) != app.types.end())
        able.push_back(&app);
    if (able.empty()) continue;
    able = by_name(std::move(able));
    const nde::App *now = nde::app_for_type(use.types.front(), apps_);
    const auto at = std::ranges::find(able, now);
    std::vector<std::string> ids;
    for (const nde::App *app : able) ids.push_back(app->id);
    add_menu(use.name, names_of(able), at == able.end() ? -1 : static_cast<int>(at - able.begin()),
             [this, ids, types = use.types](int i) {
               const nde::App *app =
                   i >= 0 && static_cast<std::size_t>(i) < ids.size() ? apps_.get(ids[static_cast<std::size_t>(i)]) : nullptr;
               if (!app) return;
               std::vector<std::string> can;
               std::ranges::copy_if(types, std::back_inserter(can), [&](const std::string &type) {
                 return std::ranges::find(app->types, type) != app->types.end();
               });
               if (!nde::set_default_app(can, app->id)) std::fputs("nexo-settings: cannot save mimeapps.list\n", stderr);
               refresh();
             }, icons_of(able));
  }

  std::vector<const nde::App *> terminals;
  for (const auto &[id, app] : apps_.all())
    if (app.listed && app.for_us && std::ranges::find(app.categories, "TerminalEmulator") != app.categories.end())
      terminals.push_back(&app);
  if (terminals.empty()) return;
  terminals = by_name(std::move(terminals));
  std::vector<std::string> ids;
  for (const nde::App *app : terminals) ids.push_back(app->id);
  const auto at = std::ranges::find(terminals, nde::terminal_app(apps_));
  add_menu(_("Terminal"), names_of(terminals),
           at == terminals.end() ? -1 : static_cast<int>(at - terminals.begin()), [this, ids](int i) {
             if (i < 0 || static_cast<std::size_t>(i) >= ids.size()) return;
             if (!nde::set_terminal_app(ids[static_cast<std::size_t>(i)]))
               std::fputs("nexo-settings: cannot save xdg-terminals.list\n", stderr);
             refresh();
           }, icons_of(terminals));
}

void SettingsWindow::fill_startup() {
  add_title(_("Startup"));
  add_text(_("What starts together with the desktop."));
  const std::vector<nde::StartEntry> entries = nde::start_entries(nde::AppContext::from_environment());
  std::vector<const nde::App *> others;
  for (const auto &[id, app] : apps_.all())
    if (app.listed && app.for_us && std::ranges::none_of(entries, [&](const auto &e) { return e.app.id == app.id; }))
      others.push_back(&app);
  others = by_name(std::move(others));
  std::vector<std::string> ids;
  for (const nde::App *app : others) ids.push_back(app->id);
  if (!others.empty())
    add_menu(_("Add a program"), names_of(others), -1, [this, ids](int i) {
      const nde::App *app =
          i >= 0 && static_cast<std::size_t>(i) < ids.size() ? apps_.get(ids[static_cast<std::size_t>(i)]) : nullptr;
      if (app && !nde::add_start_entry(*app)) std::fputs("nexo-settings: cannot save the entry\n", stderr);
      refresh();
    }, icons_of(others));
  for (const nde::StartEntry &entry : entries)
    add_switch(nde::printable(entry.app.name), entry.on, [this, id = entry.app.id](bool on) {
      if (!nde::set_start_entry(id, on)) std::fputs("nexo-settings: cannot save the entry\n", stderr);
      refresh();
    });
  if (entries.empty()) add_text(_("Nothing yet."));
}

}  // namespace nexo
