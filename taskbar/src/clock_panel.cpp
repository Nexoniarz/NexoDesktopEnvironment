// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "clock_panel.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <ctime>
#include <utility>

#include "i18n.hpp"
#include "text.hpp"
#include "times.hpp"

namespace nde {

namespace {

constexpr int kEdge = 12, kInner = 336, kWidth = kInner + 2 * kEdge;
constexpr int kDays = 300;       // the calendar's height
constexpr int kHeading = 36, kGap = 8;
constexpr int kLeastList = 96;   // one and a half: it can be seen that there are more
constexpr int kClear = 110;

// "14:05", or "Dec 27, 14:05" for another day.
std::string time_of(std::int64_t when) {
  const auto then = static_cast<std::time_t>(when);
  const std::time_t now = std::time(nullptr);
  std::tm that{}, today{};
  if (!localtime_r(&then, &that) || !localtime_r(&now, &today)) return {};
  const std::string time = format_time(twelve_hours() ? "%I:%M %p" : "%H:%M", that);
  if (that.tm_year == today.tm_year && that.tm_yday == today.tm_yday) return time;
  // xgettext:no-c-format
  return format_time(_("%b %e"), that) + ", " + time;
}

}  // namespace

ListRow missed_row(const Missed &m, const std::string &app, const std::string &icon) {
  ListRow row;
  std::string text = printable(m.text), title = printable(m.title);
  row.hint = title + (text.empty() ? "" : "\n" + text);
  std::ranges::replace(text, '\n', ' ');
  row.name = title.empty() ? printable(app) : title;
  row.state = time_of(m.when);
  for (const std::string &part : {title.empty() ? std::string() : printable(app), text})
    if (!part.empty()) row.state += " · " + part;
  row.icon = icon;
  row.spare_icon = "preferences-system-notifications-symbolic";
  row.forget_hint = _("Remove");
  return row;
}

ClockPanel::ClockPanel(std::function<void()> clear)
    : N_Popover(kWidth, kDays + 2 * kEdge), clear_(std::move(clear)),
      calendar_(new N_Calendar(kEdge, kEdge, kInner, kDays)) {
  copy_label(_("Calendar and notifications"));
  end();
  resizable(nullptr);
}

void ClockPanel::fill(const std::vector<ListRow> &rows, int most) {
  const int scrolled = list_position(*this);
  // Later: one of them may have called us.
  for (int i = children(); i-- > 0;) {
    N_Widget *old = child(i);
    if (old == calendar_) continue;
    remove(old);
    Ntk::delete_widget(old);
  }
  constexpr int kAround = 2 * kEdge + kHeading;
  const int beside_days = most - kAround - kGap - kDays;
  const bool days = rows.empty() || beside_days >= std::min(kLeastList, list_height(rows));
  int below = kEdge;
  if (!rows.empty()) {
    const int height = std::max(1, std::min(list_height(rows), days ? beside_days : most - kAround));
    add_rows(rows, height, scrolled);
    below += kHeading + height + kGap;
  }
  if (days) {
    calendar_->position(kEdge, below);
    calendar_->show();
    below += kDays + kGap;
  } else {
    calendar_->hide();
  }
  const int height = below - kGap + kEdge;
  if (height != h()) size(kWidth, height);
  redraw();
}

void ClockPanel::add_rows(const std::vector<ListRow> &rows, int height, int scrolled) {
  N_Group *before = N_Group::current();
  begin();
  auto *title = new N_Box(kEdge, kEdge, kInner - kClear, kHeading - 4);
  title->copy_label(_("Notifications"));
  title->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  title->labelcolor(N_Relief::color(RELIEF_TEXT));
  title->labelfont(NTK_HELVETICA_BOLD);
  auto *clear = new N_Button(kEdge + kInner - kClear, kEdge, kClear, kHeading - 4);
  clear->copy_label(_("Remove all"));
  N_Relief::style(clear, RELIEF_STYLE_QUIET);
  clear->labelcolor(N_Relief::color(RELIEF_TEXT));
  clear->on([this] { clear_(); });
  add_list(kEdge, kEdge + kHeading, kInner, height, rows, "", scrolled);
  end();
  N_Group::current(before);
}

}  // namespace nde
