// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "desks.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <utility>

#include "backdrop.hpp"
#include "i18n.hpp"
#include "text.hpp"

namespace nde {

namespace {
constexpr int kGap = 8, kLine = 2;
constexpr int kNarrowest = 56, kWidest = 160;
}  // namespace

class DeskStrip::Key : public N_Button {
 public:
  Key(DeskStrip &strip, std::size_t number) : N_Button(0, 0, 10, kHigh), strip_(strip), number_(number) {
    visible_focus(1);
    const std::string &name = strip.desks_[number].name;
    const int shown = static_cast<int>(number) + 1;
    copy_label((name.empty() ? format(_("Workspace %d"), shown) : name).c_str());
    copy_tooltip(label());
    on([this] { strip_.chosen_(number_); });
  }

 protected:
  void draw() override {
    strip_.behind_.draw(x(), y(), w(), h());
    const Desk &desk = strip_.desks_[number_];
    const bool over = Ntk::belowmouse() == this, focused = Ntk::focus() == this && N_Relief::focus_visible();
    const int radius = std::min(N_Relief::radius(RELIEF_RADIUS_KEY), h() / 4);
    N_Theme::fill_rounded(x(), y(), w(), h(), radius, N_Relief::color(over ? RELIEF_KEY_HOVER : RELIEF_PLANE));
    n_push_clip(x() + kLine, y() + kLine, w() - 2 * kLine, h() - 2 * kLine);
    for (const Desk::Window &window : desk.windows) draw_window(window);
    if (desk.windows.empty()) {
      n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LG).size);
      n_color(N_Relief::color(RELIEF_TEXT_MUTED));
      n_draw(std::to_string(number_ + 1).c_str(), x(), y(), w(), h(), NTK_ALIGN_CENTER, nullptr, 0);
    }
    n_pop_clip();
    const Relief_Role edge = desk.current || focused ? RELIEF_ACCENT : RELIEF_LINE;
    N_Theme::line_rounded(x(), y(), w(), h(), radius, N_Relief::rgb(edge), desk.current || focused ? kLine : 1);
  }

 private:
  void draw_window(const Desk::Window &window) const {
    const auto at = [](double part, int all) { return static_cast<int>(std::lround(std::clamp(part, -1.0, 2.0) * all)); };
    const int left = x() + at(window.x, w()), top = y() + at(window.y, h());
    const int width = std::max(at(window.w, w()), 6), height = std::max(at(window.h, h()), 6);
    const int radius = std::min(N_Relief::radius(RELIEF_RADIUS_KEY) / 3, height / 3);
    N_Theme::fill_rounded(left, top, width, height, radius, N_Relief::color(RELIEF_KEY));
    N_Theme::line_rounded(left, top, width, height, radius, N_Relief::rgb(RELIEF_TEXT_MUTED), 1);
    if (window.icon && window.icon->w() <= width && window.icon->h() <= height)
      window.icon->draw(left + (width - window.icon->w()) / 2, top + (height - window.icon->h()) / 2);
  }

  DeskStrip &strip_;
  const std::size_t number_;
};

DeskStrip::DeskStrip(const Backdrop &behind, std::function<void(std::size_t)> chosen)
    : N_Group(0, 0, 10, kHigh), behind_(behind), chosen_(std::move(chosen)) {
  resizable(nullptr);
  end();
}

bool DeskStrip::set(std::vector<Desk> desks) {
  if (desks == desks_) return false;
  const bool same_keys = std::ranges::equal(desks, desks_, {}, &Desk::name, &Desk::name);
  desks_ = std::move(desks);
  if (same_keys) return true;
  while (children() > 0) {
    N_Widget *old = child(children() - 1);
    remove(old);
    Ntk::delete_widget(old);  // later: it may have called us
  }
  for (std::size_t i = 0; desks_.size() > 1 && i < desks_.size(); ++i) {
    N_Group *before = N_Group::current();
    N_Group::current(nullptr);
    add(new Key(*this, i));
    N_Group::current(before);
  }
  return true;
}

int DeskStrip::each() const {
  const int shape = kHigh * Ntk::w() / std::max(Ntk::h(), 1);  // as the screen
  return std::clamp(shape, kNarrowest, kWidest);
}

int DeskStrip::wanted_width(int most) const {
  const int count = children();
  if (count == 0) return 0;
  const int smallest = count * (kNarrowest + kGap) - kGap;
  return most < smallest ? 0 : std::min(count * (each() + kGap) - kGap, most);
}

void DeskStrip::place(int x, int y, int w) {
  resize(x, y, std::max(w, 1), kHigh);
  const int count = children();
  if (w <= 0 || count == 0) return hide();
  show();
  const int one = (w + kGap) / count - kGap;
  for (int i = 0; i < count; ++i) child(i)->resize(x + i * (one + kGap), y, one, kHigh);
}

}  // namespace nde
