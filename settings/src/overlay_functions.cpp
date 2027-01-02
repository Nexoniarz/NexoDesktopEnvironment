// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// More pages that only the overlay has: what one does rather than sets. Programs to start, the
// windows that are open, pictures of the screen, and how busy the computer is.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Progress.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Task.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "menus.hpp"
#include "run_app.hpp"
#include "sizes.hpp"
#include "text.hpp"
#include "usage.hpp"
#include "window.hpp"
#include "x11.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kGap = 12;
constexpr double kSecond = 1;
constexpr std::uint32_t kFromPager = 2;  // the user wants it, not a program

void with_icon(N_Button &key, N_Image *icon) {
  key.image(icon);
  key.align(NTK_ALIGN_IMAGE_NEXT_TO_TEXT | NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  key.horizontal_label_margin(kGap);
}

struct Open {
  xcb_window_t id = XCB_WINDOW_NONE;
  std::string title, icon;
};

// Those that have a place in the taskbar, the last one in use first.
std::vector<Open> open_windows(const nde::X11 &x, const nde::Apps &apps) {
  constexpr std::uint32_t kMostWindows = 1024, kMostValues = 32;
  std::vector<Open> out;
  if (!x.ok()) return out;
  const auto has = [&](xcb_window_t window, const char *property, std::initializer_list<const char *> wanted) {
    const auto values = x.values(window, x.atom(property), XCB_ATOM_ATOM, kMostValues);
    return std::ranges::any_of(wanted, [&](const char *name) { return std::ranges::find(values, x.atom(name)) != values.end(); });
  };
  auto all = x.values(x.root(), x.atom("_NET_CLIENT_LIST_STACKING"), XCB_ATOM_WINDOW, kMostWindows);
  std::ranges::reverse(all);
  for (const xcb_window_t window : all) {
    if (has(window, "_NET_WM_WINDOW_TYPE", {"_NET_WM_WINDOW_TYPE_DOCK", "_NET_WM_WINDOW_TYPE_DESKTOP"}) ||
        has(window, "_NET_WM_STATE", {"_NET_WM_STATE_SKIP_TASKBAR"}))
      continue;
    const auto names = x.class_of(window);
    const nde::App *app = apps.of_window({names.name, names.instance});
    std::string title = x.text(window, x.atom("_NET_WM_NAME"));
    if (title.empty()) title = x.text(window, XCB_ATOM_WM_NAME);
    if (title.empty()) title = app ? app->name : names.name;
    out.push_back({window, std::move(title), app ? app->icon : std::string("application-x-executable")});
  }
  return out;
}

}  // namespace

// What is measured, and the answer before, as only two of them tell how much was used.
struct Performance {
  std::shared_ptr<Sampler> sampler = std::make_shared<Sampler>();
  std::optional<Snapshot> before;
  std::optional<Now> now;
  bool measuring = false;
  N_Task task;
};

void SettingsWindow::start_and_leave(const std::vector<std::string> &command) {
  if (const int error = nde::launch(command, "")) return n_alert(_("%s can't be started: %s"), command.front().c_str(), std::strerror(error));
  if (leave_) leave_();
}

// The kinds first, as a long list is slow to go through with a controller.
void SettingsWindow::fill_start_programs() {
  add_title(_("Programs"));
  load_apps();
  const auto groups = nde::programs_by_category(apps_);
  if (groups.empty()) return add_text(_("There are no programs."));
  constexpr int kColumns = 2, kHigh = 48, kIcon = 28;
  const int wide = (room() - (kColumns - 1) * kGap) / kColumns;
  int column = 0;
  const auto add = [&](const std::string &name, N_Image *icon) {
    auto *key = new N_Button(left() + column * (wide + kGap), y_, wide, kHigh);
    n_font(key->labelfont(), key->labelsize());
    key->copy_label(nde::shortened(nde::printable(name), wide - kIcon - 4 * kGap).c_str());
    with_icon(*key, icon);
    if (++column == kColumns) {
      column = 0;
      y_ += kHigh + kGap;
    }
    return key;
  };
  const auto chosen = std::ranges::find(groups, program_group_, [](const auto &group) { return group.first; });
  const auto show = [this](std::string group) {
    program_group_ = std::move(group);
    from_first_ = true;
    page_group_->scroll_to(0, 0);
    refresh();
  };
  if (chosen == groups.end()) {
    for (const auto &[name, programs] : groups)
      add(name + "  (" + std::to_string(programs.size()) + ")", nde::find_icon(programs.front()->icon, kIcon))->on([show, name] { show(name); });
  } else {
    N_Button *back = add_key(_("All kinds"), left());
    with_icon(*back, nde::first_icon({"go-previous-symbolic"}, kKey / 2));
    back->on([show] { show(""); });
    y_ += kKey + kGap;
    add_heading(chosen->first);
    for (const nde::App *app : chosen->second)
      add(app->name, nde::find_icon(app->icon, kIcon))->on([this, app = *app] {
        nde::run_app(apps_, app, app.command);
        if (leave_) leave_();
      });
  }
  if (column > 0) y_ += kHigh + kGap;
}

void SettingsWindow::fill_open_windows() {
  add_title(_("Open windows"));
  load_apps();
  const nde::X11 x;
  constexpr std::uint32_t kMostDesks = 12;
  const auto count = x.ok() ? x.values(x.root(), x.atom("_NET_NUMBER_OF_DESKTOPS"), XCB_ATOM_CARDINAL, 1) : std::vector<std::uint32_t>();
  const auto now = x.ok() ? x.values(x.root(), x.atom("_NET_CURRENT_DESKTOP"), XCB_ATOM_CARDINAL, 1) : std::vector<std::uint32_t>();
  if (!count.empty() && count[0] > 1) {
    add_heading(_("Workspaces"));
    const std::uint32_t desks = std::min(count[0], kMostDesks);
    const int wide = (room() - (static_cast<int>(desks) - 1) * kGap) / static_cast<int>(desks);
    for (std::uint32_t i = 0; i < desks; ++i) {
      auto *key = new N_Button(left() + static_cast<int>(i) * (wide + kGap), y_, wide, kKey);
      key->copy_label(std::to_string(i + 1).c_str());
      if (!now.empty() && now[0] == i) N_Relief::style(key, RELIEF_STYLE_PRIMARY);
      key->on([this, i] {
        const nde::X11 to;
        if (!to.ok()) return;
        to.ask(to.root(), to.atom("_NET_CURRENT_DESKTOP"), {i, XCB_CURRENT_TIME, 0, 0, 0});
        xcb_flush(to.conn());
        look_again();
      });
    }
    y_ += kKey + 2 * kGap;
  }
  const std::vector<Open> windows = open_windows(x, apps_);
  if (windows.empty()) return add_text(_("No window is open."));
  constexpr int kHigh = 48, kIcon = 28, kClose = 110;
  for (const Open &one : windows) {
    const int wide = room() - kGap - kClose;
    auto *key = new N_Button(left(), y_, wide, kHigh);
    n_font(key->labelfont(), key->labelsize());
    key->copy_label(nde::shortened(nde::printable(one.title), wide - kIcon - 4 * kGap).c_str());
    with_icon(*key, nde::find_icon(one.icon, kIcon));
    key->on([this, id = one.id] {
      const nde::X11 to;
      if (!to.ok()) return;
      to.activate(id);
      xcb_flush(to.conn());
      if (leave_) leave_();
    });
    auto *close = new N_Button(left() + wide + kGap, y_, kClose, kHigh);
    close->copy_label(_("Close"));
    close->on([this, id = one.id] {
      const nde::X11 to;
      if (!to.ok()) return;
      to.ask(id, to.atom("_NET_CLOSE_WINDOW"), {XCB_CURRENT_TIME, kFromPager, 0, 0, 0});
      xcb_flush(to.conn());
      look_again();
    });
    y_ += kHigh + kGap;
  }
}

// What was asked of the window manager takes a moment.
void SettingsWindow::look_again() {
  constexpr double kSoon = 0.3;
  Ntk::remove_timeout(on_fill, this);
  Ntk::add_timeout(kSoon, on_fill, this);
}

void SettingsWindow::fill_pictures() {
  add_title(_("Picture of the screen"));
  const auto add = [this](const char *name, std::initializer_list<const char *> icons, std::vector<std::string> options) {
    N_Button *key = add_key(name, left());
    key->size(room(), kKey);
    constexpr int kIcon = 20;
    with_icon(*key, nde::first_icon(icons, kIcon));
    options.insert(options.begin(), "nexo-screenshot");
    key->on([this, command = std::move(options)] { start_and_leave(command); });
    y_ += kKey + kGap;
  };
  // The overlay needs a moment to go, or it would be in the picture.
  const std::string later = "--delay=1";
  add(_("The whole screen"), {"video-display-symbolic"}, {"--screen", later});
  add(_("The window in use"), {"window-symbolic", "view-restore-symbolic"}, {"--window", later});
  add(_("A part of the screen"), {"edit-select-all-symbolic", "view-fullscreen-symbolic"}, {"--area", later});
  add(_("The whole screen, to draw on it"), {"document-edit-symbolic"}, {"--screen", "--edit", later});
  add_text(_("For a part the mouse is needed: press Home twice after you close this, and the controller is one."));
}

void SettingsWindow::fill_performance() {
  add_title(_("Performance"));
  if (!performance_) performance_ = std::make_shared<Performance>();
  if (!Ntk::has_timeout(on_measure, this)) measure();
  const auto &now = performance_->now;
  if (!now) return add_text(_("Measuring…"));
  const Snapshot &seen = now->snapshot;
  const auto add_bar = [this](const std::string &name, double part, const std::string &more) {
    constexpr int kLine = 24, kBar = 14, kMore = 300;
    auto *text = new N_Box(left(), y_, room() - kMore, kLine);
    text->copy_label(name.c_str());
    text->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    auto *value = new N_Box(left() + room() - kMore, y_, kMore, kLine);
    value->copy_label(more.c_str());
    value->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    auto *bar = new N_Progress(left(), y_ + kLine, room(), kBar);
    bar->minimum(0);
    bar->maximum(1);
    bar->value(static_cast<float>(std::clamp(part, 0.0, 1.0)));
    y_ += kLine + kBar + kGap;
  };
  const auto percent = [](double part) { return std::to_string(std::lround(100 * std::clamp(part, 0.0, 1.0))) + "%"; };
  const auto degrees = [](const std::optional<double> &value) { return value ? "  ·  " + std::to_string(std::lround(*value)) + " °C" : std::string(); };
  const auto used_of = [](std::uint64_t used, std::uint64_t all) { return nde::size_text(used) + " / " + nde::size_text(all); };
  constexpr double kThousand = 1000;
  std::array<char, 32> speed{};
  std::snprintf(speed.data(), speed.size(), "  ·  %.1f GHz", seen.megahertz / kThousand);
  add_bar(_("Processor"), now->processor, percent(now->processor) + (seen.megahertz > 0 ? speed.data() : "") + degrees(seen.degrees));
  if (seen.memory > 0) {
    const std::uint64_t used = seen.memory - std::min(seen.available, seen.memory);
    add_bar(_("Memory"), static_cast<double>(used) / static_cast<double>(seen.memory), used_of(used, seen.memory));
  }
  for (const Card &card : seen.cards) {
    add_bar(nde::printable(card.name), card.busy, percent(card.busy) + degrees(card.degrees) +
                                                      (card.watts ? "  ·  " + std::to_string(std::lround(*card.watts)) + " W" : std::string()));
    if (card.all > 0) add_bar(_("Its memory"), static_cast<double>(card.used) / static_cast<double>(card.all), used_of(card.used, card.all));
  }
  add_bar(_("Disks"), now->disk, percent(now->disk));
  double received = 0, sent = 0;
  for (const LinkUse &link : now->links) {
    received += link.received;
    sent += link.sent;
  }
  const auto a_second = [](double bytes) { return nde::format(_("%s a second"), nde::size_text(static_cast<std::uint64_t>(std::max(bytes, 0.0)))); };
  y_ += kGap / 2;
  add_facts({{_("Received"), a_second(received)}, {_("Sent"), a_second(sent)}, {_("The computer is on for"), duration_text(seen.up)}});
  y_ += kGap;
  if (nde::has_program("nexo-monitor")) {
    N_Button *all = add_key(_("All processes…"), left());
    all->on([this] { start_and_leave({"nexo-monitor"}); });
    y_ += kKey + kGap;
  }
}

// On another thread: it looks at each process, and a driver may be slow.
void SettingsWindow::measure() {
  if (std::exchange(performance_->measuring, true)) return;
  performance_->task = N_Task::run([sampler = performance_->sampler] { return std::make_shared<Snapshot>(sampler->take()); },
                                   [this](const std::shared_ptr<Snapshot> &seen) {
                                     Performance &p = *performance_;
                                     p.measuring = false;
                                     const bool first = !p.before;
                                     Now now = compare(p.before ? &*p.before : nullptr, *seen);
                                     p.before = *seen;
                                     if (!first) p.now = std::move(now);
                                     constexpr double kFirst = 0.3;  // the first numbers don't have to wait
                                     Ntk::remove_timeout(on_measure, this);
                                     Ntk::add_timeout(first ? kFirst : kSecond, on_measure, this);
                                     if (!first) refresh();
                                   },
                                   this);
}

void SettingsWindow::on_measure(void *data) {
  auto *self = static_cast<SettingsWindow *>(data);
  if (self->page_ == Page::Performance) self->measure();
  else self->performance_.reset();
}

}  // namespace nexo
