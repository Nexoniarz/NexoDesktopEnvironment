// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "facts.hpp"

#include <NTK/N_Group.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/n_draw.H>

#include <utility>

#include "text.hpp"

namespace nde {

namespace {

class FactsCard : public N_Widget {
 public:
  static constexpr int kRow = 34, kPad = 6;

  FactsCard(int x, int y, int w, Facts facts)
      : N_Widget(x, y, w, static_cast<int>(facts.size()) * kRow + 2 * kPad), facts_(std::move(facts)) {}

 protected:
  void draw() override {
    constexpr int kInset = 16;
    n_rectf(x(), y(), w(), h(), parent()->color());
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), N_Relief::color(RELIEF_KEY));
    const int name_width = w() * 2 / 5 - kInset, value_x = x() + w() * 2 / 5;
    const int room = x() + w() - kInset - value_x;
    int at = y() + kPad;
    for (const auto &[name, value] : facts_) {
      if (at > y() + kPad) {
        n_color(N_Relief::color(RELIEF_LINE));
        n_xyline(x() + kInset, at, x() + w() - kInset);
      }
      n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
      n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
      n_draw(shortened(name, name_width).c_str(), x() + kInset, at, name_width, kRow,
             NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
      n_color(N_Relief::color(RELIEF_TEXT));
      n_draw(shortened(value, room).c_str(), value_x, at, room, kRow, NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE,
             nullptr, 0);
      at += kRow;
    }
  }

 private:
  const Facts facts_;
};

}  // namespace

int add_facts(int x, int y, int w, const Facts &facts) {
  Facts known;
  for (const auto &[name, value] : facts)
    if (!value.empty()) known.emplace_back(name, printable(value));
  return known.empty() ? 0 : (new FactsCard(x, y, w, std::move(known)))->h();
}

}  // namespace nde
