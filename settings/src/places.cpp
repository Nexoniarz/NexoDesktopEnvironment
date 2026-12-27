// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "places.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <utility>

#include "icons.hpp"

namespace nexo {

namespace {

constexpr int kPad = 8, kRow = 40, kIcon = 18;

class Place : public N_Button {
 public:
  Place(int x, int y, int w, const std::string &name, const std::vector<std::string> &icons)
      : N_Button(x, y, w, kRow - 2), icons_(icons) {
    N_Relief::style(this, RELIEF_STYLE_QUIET);
    copy_label(name.c_str());
    visible_focus(0);  // the list has it, for the arrow keys
  }

  void current(bool current) {
    current_ = current;
    redraw();
  }

 protected:
  void draw() override {
    // Quiet keys don't paint what is behind them.
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    const bool over = Ntk::belowmouse() == this;
    if (current_)
      N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::rgb(RELIEF_CHOSEN));
    else if (over)
      N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::color(RELIEF_WELL));
    constexpr int kIconAt = 14, kTextAt = 44, kMark = 4;
    if (current_)
      N_Theme::fill_rounded(x() + 4, y() + h() / 4.0, kMark, h() / 2.0, kMark / 2.0, N_Relief::rgb(RELIEF_ACCENT));
    N_Image *icon = nullptr;  // each time, as its colour goes with the theme's
    for (const std::string &name : icons_)
      if (!icon) icon = nde::find_icon(name, kIcon);
    if (icon) icon->draw(x() + kIconAt, y() + (h() - icon->h()) / 2);
    n_font(current_ ? NTK_HELVETICA_BOLD : NTK_HELVETICA, labelsize());
    n_color(N_Relief::color(current_ || over ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    n_draw(label(), x() + kTextAt, y(), w() - kTextAt - 8, h(), NTK_ALIGN_LEFT | NTK_ALIGN_CLIP, nullptr, 0);
  }
  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE) redraw();
    return N_Button::handle(event);
  }

 private:
  const std::vector<std::string> icons_;
  bool current_ = false;
};

}  // namespace

Places::Places(int x, int y, int w, int h, std::function<void(int)> chosen)
    : N_Group(x, y, w, h), chosen_(std::move(chosen)) {
  end();
  resizable(nullptr);
}

void Places::add_place(const std::string &name, const std::vector<std::string> &icons) {
  const int place = children();
  auto *line = new Place(x() + kPad, y() + kPad + place * kRow, w() - 2 * kPad, name, icons);
  line->current(place == current_);
  line->on([this, place] { go(place); });
  add(line);
}

void Places::choose(int place) {
  current_ = place;
  for (int i = 0; i < children(); ++i)
    if (auto *line = dynamic_cast<Place *>(child(i))) line->current(i == place);
}

void Places::go(int place) {
  place = std::clamp(place, 0, children() - 1);
  if (place == current_) return;
  choose(place);
  chosen_(place);
}

int Places::handle(int event) {
  if (event == NTK_FOCUS) return 1;
  if (event == NTK_UNFOCUS) return 1;
  if (event == NTK_PUSH) take_focus();
  if (event == NTK_KEYBOARD && Ntk::focus() == this) {
    switch (Ntk::event_key()) {
      case NTK_Down: go(current_ + 1); return 1;
      case NTK_Up: go(current_ - 1); return 1;
      case NTK_Home: go(0); return 1;
      case NTK_End: go(children() - 1); return 1;
      default: break;
    }
  }
  return N_Group::handle(event);
}

void Places::draw() {
  if (damage() & ~NTK_DAMAGE_CHILD) {
    n_rectf(x(), y(), w(), h(), parent()->color());
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), N_Relief::color(RELIEF_PLANE));
  }
  N_Group::draw();
}

}  // namespace nexo
