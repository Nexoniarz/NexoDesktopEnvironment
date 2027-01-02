// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "side_list.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <utility>

#include "look.hpp"
#include "icons.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kPad = 8, kRow = 35, kHeading = 26;
constexpr int kIconAt = 14, kIconGap = 12, kEnd = 8;  // in a line

}  // namespace

class Place : public N_Button {
 public:
  Place(int x, int y, int w, const std::string &name, const std::vector<std::string> &icons, int size)
      : N_Button(x, y, w, kRow - 2), icons_(icons), size_(size) {
    N_Relief::style(this, RELIEF_STYLE_QUIET);
    copy_label(name.c_str());
    visible_focus(0);  // the list has it, for the arrow keys
  }

  void compact(bool compact) {
    if (compact) copy_tooltip(label());
    else tooltip(nullptr);
    compact_ = compact;
    redraw();
  }

  void current(bool current) {
    current_ = current;
    redraw();
  }

  // Files that are dragged would go there.
  void dropped_on(bool on) {
    if (std::exchange(dropped_on_, on) != on) redraw();
  }

  // The current one has bold letters, which are wider.
  int wanted_width() const {
    n_font(NTK_HELVETICA_BOLD, labelsize());
    return kIconAt + size_ + kIconGap + static_cast<int>(std::ceil(n_width(label()))) + kEnd;
  }

 protected:
  void draw() override {
    // Quiet keys don't paint what is behind them.
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    const bool over = Ntk::belowmouse() == this;
    if (current_)
      N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::rgb(RELIEF_CHOSEN));
    else if (over)
      N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::color(RELIEF_HOVER));
    if (dropped_on_) N_Theme::line_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::rgb(RELIEF_ACCENT), 2);
    constexpr int kMark = 4;
    const int text_at = kIconAt + size_ + kIconGap;
    if (current_)
      N_Theme::fill_rounded(x() + 4, y() + h() / 4.0, kMark, h() / 2.0, corner_of(kMark), N_Relief::rgb(RELIEF_ACCENT));
    N_Image *icon = nullptr;  // each time, as its colour goes with the theme's
    for (const std::string &name : icons_)
      if (!icon) icon = find_icon(name, size_);
    if (icon) icon->draw(compact_ ? x() + (w() - icon->w()) / 2 : x() + kIconAt, y() + (h() - icon->h()) / 2);
    if (compact_) return;
    n_font(current_ ? NTK_HELVETICA_BOLD : NTK_HELVETICA, labelsize());
    n_color(N_Relief::color(current_ || over ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    const int room = w() - text_at - kEnd;
    n_draw(shortened(label(), room).c_str(), x() + text_at, y(), room, h(), NTK_ALIGN_LEFT | NTK_ALIGN_CLIP, nullptr, 0);
  }
  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE) redraw();
    return N_Button::handle(event);
  }

 private:
  const std::vector<std::string> icons_;
  const int size_;
  bool current_ = false, compact_ = false, dropped_on_ = false;
};

SideList::SideList(int x, int y, int w, int h, std::function<void(int)> chosen)
    : N_Group(x, y, w, h), chosen_(std::move(chosen)) {
  list_ = new N_Scroll(x + kPad, y + kPad, w - 2 * kPad, h - 2 * kPad);
  list_->type(N_Scroll::VERTICAL);
  list_->box(NTK_FLAT_BOX);
  list_->end();
  end();
  resizable(list_);
}

void SideList::add_place(const std::string &name, const std::vector<std::string> &icons) {
  const int place = static_cast<int>(places_.size());
  auto *line = new Place(list_->x(), list_->y() + below_, list_->w(), name, icons, icon_size_);
  below_ += kRow;
  line->current(place == current_);
  if (compact_) line->compact(true);
  line->on([this, place] { go(place); });
  list_->add(line);
  places_.push_back(line);
  fit_lines();
}

void SideList::compact(bool compact) {
  if (compact == compact_) return;
  compact_ = compact;
  for (Place *line : places_) line->compact(compact);
  for (N_Box *box : headings_) box->labeltype(compact ? NTK_NO_LABEL : NTK_NORMAL_LABEL);
}

void SideList::icon_size(int size) { icon_size_ = std::clamp(size, 8, kRow - 3); }

void SideList::add_heading(const std::string &text) {
  constexpr int kInset = 14;
  auto *box = new N_Box(list_->x() + kInset, list_->y() + below_, list_->w() - kInset, kHeading);
  box->copy_label(text.c_str());
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  box->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  box->labelfont(NTK_HELVETICA_BOLD);
  headings_.push_back(box);
  list_->add(box);
  below_ += kHeading;
  fit_lines();
}

void SideList::choose(int place) {
  current_ = place;
  for (std::size_t i = 0; i < places_.size(); ++i) places_[i]->current(static_cast<int>(i) == place);
  if (place < 0 || static_cast<std::size_t>(place) >= places_.size()) return;
  const Place &line = *places_[static_cast<std::size_t>(place)];
  const int above = list_->y() - line.y(), under = line.y() + line.h() - list_->y() - list_->h();
  if (above > 0) list_->scroll_to(0, list_->yposition() - above);
  else if (under > 0) list_->scroll_to(0, list_->yposition() + under);
}

void SideList::clear_places() {
  list_->scroll_to(0, 0);
  for (Place *line : places_) {
    list_->remove(line);
    Ntk::delete_widget(line);
  }
  for (N_Box *box : headings_) {
    list_->remove(box);
    Ntk::delete_widget(box);
  }
  places_.clear();
  headings_.clear();
  list_->redraw();  // or what they have drawn stays between the new ones
  below_ = 0;
}

// The lines end before the scrollbar, if there is one.
void SideList::fit_lines() {
  const int width = list_->w() - bar_width();
  for (Place *line : places_) line->size(width, line->h());
}

int SideList::bar_width() const {
  constexpr int kSpace = 4;
  if (below_ <= list_->h()) return 0;
  return kSpace + (list_->scrollbar_size() ? list_->scrollbar_size() : Ntk::scrollbar_size());
}

int SideList::wanted_width() const {
  int widest = 0;
  for (const Place *line : places_) widest = std::max(widest, line->wanted_width());
  return widest + bar_width() + 2 * kPad;
}

void SideList::resize(int x, int y, int w, int h) {
  N_Group::resize(x, y, w, h);
  fit_lines();
}

void SideList::go(int place) {
  place = std::clamp(place, 0, static_cast<int>(places_.size()) - 1);
  if (place == current_) return;
  choose(place);
  chosen_(place);
}

int SideList::place_under_mouse() const {
  if (!Ntk::event_inside(list_)) return -1;
  const auto it = std::ranges::find_if(places_, [](const Place *line) { return Ntk::event_inside(line) != 0; });
  return it == places_.end() ? -1 : static_cast<int>(it - places_.begin());
}

int SideList::handle(int event) {
  if (const auto used = drops_.handle(event, place_under_mouse(), *this)) {
    for (std::size_t i = 0; i < places_.size(); ++i) places_[i]->dropped_on(static_cast<int>(i) == drops_.over());
    return *used;
  }
  if (event == NTK_FOCUS) return 1;
  if (event == NTK_UNFOCUS) return 1;
  if (event == NTK_PUSH && Ntk::event_button() == NTK_RIGHT_MOUSE && menu_) {
    if (const int place = place_under_mouse(); place >= 0) {
      menu_(place, Ntk::event_x(), Ntk::event_y());
      return 1;
    }
  }
  if (event == NTK_PUSH) take_focus();
  if (event == NTK_KEYBOARD && Ntk::focus() == this) {
    switch (Ntk::event_key()) {
      case NTK_Down: go(current_ + 1); return 1;
      case NTK_Up: go(current_ - 1); return 1;
      case NTK_Home: go(0); return 1;
      case NTK_End: go(static_cast<int>(places_.size()) - 1); return 1;
      default: break;
    }
  }
  return N_Group::handle(event);
}

void SideList::draw() {
  list_->color(N_Relief::color(RELIEF_PLANE));  // each time, as the theme can change
  for (N_Box *box : headings_) box->labelcolor(N_Relief::color(RELIEF_TEXT_MUTED));
  if (damage() & ~NTK_DAMAGE_CHILD) {
    n_rectf(x(), y(), w(), h(), parent()->color());
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), N_Relief::color(RELIEF_PLANE));
  }
  N_Group::draw();
}

}  // namespace nde
