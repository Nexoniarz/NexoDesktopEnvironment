// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "table.hpp"

#include <NTK/N_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scrollbar.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <utility>

#include "icons.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kHead = 52, kRow = 32, kBar = 14, kPad = 10, kIcon = 20, kFold = 18, kLeastName = 170;

void draw_text(const std::string &text, int x, int y, int w, int h, bool right) {
  n_draw(nde::shortened(text, w).c_str(), x, y, w, h, static_cast<N_Align>((right ? NTK_ALIGN_RIGHT : NTK_ALIGN_LEFT) | NTK_ALIGN_INSIDE), nullptr, 0);
}

// Points to the right, or down when it is open.
void draw_arrow(int x, int y, bool open) {
  constexpr int kHalf = 4;
  n_line_style(NTK_SOLID | NTK_CAP_ROUND | NTK_JOIN_ROUND, 2);
  if (open) n_line(x - kHalf, y - 2, x, y + 2, x + kHalf, y - 2);
  else n_line(x - 2, y - kHalf, x + 2, y, x - 2, y + kHalf);
  n_line_style(0);
}

N_Color hot(double heat, N_Color ground) {
  constexpr double kStrongest = 0.6, kWeakest = 0.05;
  if (heat <= 0) return ground;
  return n_color_average(N_Relief::color(RELIEF_ACCENT), ground, static_cast<float>(kWeakest + (kStrongest - kWeakest) * std::min(heat, 1.0)));
}

}  // namespace

Table::Table(int x, int y, int w, int h, Host host) : N_Group(x, y, w, h), host_(std::move(host)) {
  bar_ = new N_Scrollbar(x + w - kBar, y + kHead, kBar, h - kHead);
  bar_->on([this] {
    top_ = bar_->value();
    redraw();
  });
  end();
  resizable(nullptr);
}

int Table::inner_width() const { return w() - kBar; }

bool Table::has_room(const std::vector<Column> &columns) const {
  int room = inner_width() - kLeastName;
  for (std::size_t i = 1; i < columns.size(); ++i) room -= columns[i].width;
  return room >= 0;
}

std::size_t Table::shown_columns() const {
  int room = inner_width() - kLeastName;
  std::size_t n = 1;
  while (n < columns_.size() && room >= columns_[n].width) room -= columns_[n++].width;
  return std::min(n, columns_.size());
}

int Table::left_of(std::size_t column) const {
  if (column == 0) return x();
  int left = x() + inner_width();
  for (std::size_t i = column; i < shown_columns(); ++i) left -= columns_[i].width;
  return left;
}

int Table::line_at(int py) const {
  if (py < y() + kHead || py >= y() + h()) return -1;
  const int line = (py - y() - kHead + top_) / kRow;
  return line < static_cast<int>(lines_.size()) ? line : -1;
}

int Table::find(const Key &key) const {
  const auto it = std::ranges::find_if(lines_, [&key](const Line &line) { return !line.heading && line.key == key; });
  return it == lines_.end() ? -1 : static_cast<int>(it - lines_.begin());
}

const Key *Table::chosen() const { return find(chosen_) < 0 ? nullptr : &chosen_; }

void Table::set(std::vector<Column> columns, std::vector<Line> lines, int sorted_by, bool down) {
  columns_ = std::move(columns);
  lines_ = std::move(lines);
  sorted_by_ = sorted_by;
  down_ = down;
  scroll_to(top_);
  redraw();
}

void Table::scroll_to(int top) {
  const int all = static_cast<int>(lines_.size()) * kRow, room = std::max(h() - kHead, 1);
  top_ = std::clamp(top, 0, std::max(all - room, 0));
  bar_->value(top_, room, 0, std::max(all, room));
  bar_->linesize(kRow);
  if (all > room) bar_->show();
  else bar_->hide();
  redraw();
}

void Table::to_top() {
  chosen_ = {};
  scroll_to(0);
}

void Table::choose(const Key &key) {
  if (const int line = find(key); line >= 0) go(line);
}

void Table::go(int line) {
  chosen_ = lines_[static_cast<std::size_t>(line)].key;
  const int at = line * kRow, room = h() - kHead;
  if (at < top_) scroll_to(at);
  else if (at + kRow > top_ + room) scroll_to(at + kRow - room);
  redraw();
  host_.chosen();
}

// Over headings to the next one that can be chosen.
void Table::step(int by) {
  const int count = static_cast<int>(lines_.size()), way = by < 0 ? -1 : 1;
  const int now = find(chosen_);
  int at = now < 0 ? (by < 0 ? count - 1 : 0) : std::clamp(now + by, 0, count - 1);
  while (at >= 0 && at < count && lines_[static_cast<std::size_t>(at)].heading) at += way;
  if (at >= 0 && at < count) go(at);
}

void Table::resize(int px, int py, int pw, int ph) {
  N_Widget::resize(px, py, pw, ph);
  bar_->resize(px + pw - kBar, py + kHead, kBar, std::max(ph - kHead, 1));
  scroll_to(top_);
}

void Table::draw_head() {
  const N_Color ground = N_Relief::color(RELIEF_PLANE);
  n_rectf(x(), y(), w(), kHead, ground);
  constexpr int kTotal = 24, kName = 20, kTop = 5;
  for (std::size_t i = 0; i < shown_columns(); ++i) {
    const Column &column = columns_[i];
    const int left = left_of(i), width = i == 0 ? (shown_columns() > 1 ? left_of(1) - left : inner_width()) : column.width;
    if (column.heat > 0) n_rectf(left + 1, y(), width - 1, kHead, hot(column.heat, ground));
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LG).size);
    n_color(N_Relief::color(RELIEF_TEXT));
    draw_text(column.total, left + kPad, y() + kTop, width - 2 * kPad, kTotal, column.number);
    const bool sorted = column.id == sorted_by_;
    n_font(sorted ? NTK_HELVETICA_BOLD : NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_color(N_Relief::color(sorted ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    draw_text(sorted ? column.name + (down_ ? " ↓" : " ↑") : column.name, left + kPad, y() + kTop + kTotal, width - 2 * kPad, kName, column.number);
    if (i > 0) n_rectf(left, y() + kPad, 1, kHead - 2 * kPad, N_Relief::color(RELIEF_LINE));
  }
  n_rectf(x(), y() + kHead - 1, w(), 1, N_Relief::color(RELIEF_LINE));
}

void Table::draw_line(const Line &line, int py, bool under_pointer) {
  const int size = N_Relief::type(RELIEF_TYPE_LABEL).size;
  if (line.heading) {
    n_font(NTK_HELVETICA_BOLD, size);
    n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
    draw_text(line.cells.empty() ? "" : line.cells[0].text, x() + kPad, py, inner_width() - 2 * kPad, kRow, false);
    return;
  }
  const bool chosen = line.key == chosen_;
  const N_Color ground = N_Relief::color(chosen ? RELIEF_CHOSEN : under_pointer ? RELIEF_HOVER : RELIEF_PLANE);
  n_rectf(x(), py, inner_width(), kRow, ground);
  if (chosen) n_rectf(x(), py, 3, kRow, N_Relief::color(RELIEF_ACCENT));
  const std::size_t count = std::min(shown_columns(), line.cells.size());
  for (std::size_t i = 0; i < count; ++i) {
    const Line::Cell &cell = line.cells[i];
    int left = left_of(i);
    int width = i == 0 ? (shown_columns() > 1 ? left_of(1) - left : inner_width()) : columns_[i].width;
    if (cell.heat > 0) n_rectf(left + 1, py, width - 1, kRow - 1, hot(cell.heat, ground));
    n_font(NTK_HELVETICA, size);
    n_color(N_Relief::color(line.warns && i == 1 ? RELIEF_TEXT_DANGER : i == 1 && !columns_[1].number ? RELIEF_TEXT_SECONDARY : RELIEF_TEXT));
    if (i == 0) {
      const int before = kPad + kFold + (line.inside ? kIcon + kPad : 0);
      if (line.fold != Line::Fold::Never) draw_arrow(left + kPad + kFold / 2 - 2, py + kRow / 2, line.fold == Line::Fold::Open);
      left += before;
      width -= before;
      if (!line.inside) {
        N_Image *icon = line.icon.empty() ? nullptr : nde::find_icon(line.icon, kIcon);
        if (!icon) icon = nde::generic_icon(kIcon);
        if (icon) icon->draw(left, py + (kRow - icon->h()) / 2);
        left += kIcon;
        width -= kIcon;
      }
    }
    draw_text(cell.text, left + kPad, py, width - 2 * kPad, kRow, columns_[i].number);
  }
}

void Table::draw() {
  if (damage() & ~NTK_DAMAGE_CHILD) {
    n_push_clip(x(), y(), w(), h());
    draw_head();
    n_push_clip(x(), y() + kHead, w(), h() - kHead);
    n_rectf(x(), y() + kHead, w(), h() - kHead, N_Relief::color(RELIEF_PLANE));
    const int first = top_ / kRow, last = std::min((top_ + h() - kHead) / kRow + 1, static_cast<int>(lines_.size()));
    for (int i = first; i < last; ++i)
      draw_line(lines_[static_cast<std::size_t>(i)], y() + kHead + i * kRow - top_, i == over_);
    n_pop_clip();
    n_pop_clip();
    draw_child(*bar_);
  } else {
    update_child(*bar_);
  }
}

int Table::handle(int event) {
  const bool on_bar = bar_->visible() && Ntk::event_x() >= x() + inner_width();
  switch (event) {
    case NTK_FOCUS: case NTK_UNFOCUS: return 1;
    case NTK_ENTER: case NTK_MOVE: case NTK_LEAVE: {
      const int over = event == NTK_LEAVE || on_bar ? -1 : line_at(Ntk::event_y());
      if (std::exchange(over_, over) != over) redraw();
      N_Group::handle(event);
      return 1;
    }
    case NTK_PUSH: {
      if (on_bar) return N_Group::handle(event);
      take_focus();
      if (Ntk::event_y() < y() + kHead) {
        for (std::size_t i = shown_columns(); i-- > 0;)
          if (Ntk::event_x() >= left_of(i)) {
            host_.sort(columns_[i].id);
            break;
          }
        return 1;
      }
      const int at = line_at(Ntk::event_y());
      if (at < 0 || lines_[static_cast<std::size_t>(at)].heading) return 1;
      const Line &line = lines_[static_cast<std::size_t>(at)];
      const Key key = line.key;
      const bool folds = line.fold != Line::Fold::Never && Ntk::event_button() == NTK_LEFT_MOUSE &&
                         (Ntk::event_x() < x() + kPad + kFold || Ntk::event_clicks() > 0);
      go(at);
      if (folds) host_.fold(key);
      else if (Ntk::event_button() == NTK_RIGHT_MOUSE) host_.menu(Ntk::event_x(), Ntk::event_y());
      return 1;
    }
    case NTK_MOUSEWHEEL:
      if (Ntk::event_dy() == 0) return 0;
      scroll_to(top_ + Ntk::event_dy() * kRow * 2);
      return 1;
    case NTK_KEYBOARD: {
      const int page = std::max((h() - kHead) / kRow - 1, 1), all = static_cast<int>(lines_.size());
      const int now = find(chosen_);
      const auto fold = [&](Line::Fold from) {
        if (now >= 0 && lines_[static_cast<std::size_t>(now)].fold == from) host_.fold(Key(chosen_));
      };
      if (Ntk::event_state(NTK_CTRL | NTK_ALT | NTK_META)) return 0;
      switch (Ntk::event_key()) {
        case NTK_Up: step(-1); return 1;
        case NTK_Down: step(1); return 1;
        case NTK_Page_Up: step(-page); return 1;
        case NTK_Page_Down: step(page); return 1;
        case NTK_Home: step(-all); return 1;
        case NTK_End: step(all); return 1;
        case NTK_Left: fold(Line::Fold::Open); return 1;
        case NTK_Right: fold(Line::Fold::Closed); return 1;
        case NTK_Menu:
          if (now >= 0) host_.menu(x() + kPad, y() + kHead + (now + 1) * kRow - top_);
          return 1;
        default: return 0;
      }
    }
    default: return N_Group::handle(event);
  }
}

}  // namespace nexo
