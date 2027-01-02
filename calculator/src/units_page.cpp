// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Box.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>

#include "i18n.hpp"
#include "pages.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kRow = 40, kBar = 16;
constexpr int kDigits = 12;  // enough to read; copied are all

}  // namespace

// The amount in all units of its kind. A click copies one.
class UnitsPage::UnitList : public N_Widget {
 public:
  explicit UnitList(UnitsPage &page) : N_Widget(0, 0, 10, 10), page_(page) {}

  void show_amount(const std::optional<Real> &amount) {
    values_.clear();
    copied_ = -1;
    const UnitKind &kind = unit_kinds()[page_.kind_];
    const Unit &from = kind.units[static_cast<std::size_t>(std::max(page_.units_->value(), 0))];
    for (const Unit &to : kind.units) {
      try {
        values_.push_back(amount ? std::optional(convert(*amount, from, to)) : std::nullopt);
      } catch (const CalcError &) {
        values_.emplace_back();  // too large in this one
      }
    }
    redraw();
  }

  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE || event == NTK_MOVE) {
      redraw();
      return 1;
    }
    if (event == NTK_PUSH) return 1;
    if (event == NTK_RELEASE && Ntk::event_inside(this)) {
      const int row = (Ntk::event_y() - y()) / kRow;
      if (row < std::ssize(values_) && values_[static_cast<std::size_t>(row)]) {
        const std::string text = values_[static_cast<std::size_t>(row)]->text(page_.session_.point());
        Ntk::copy(text.c_str(), static_cast<int>(text.size()), 1);
        copied_ = row;
        redraw();
      }
      return 1;
    }
    return N_Widget::handle(event);
  }

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    constexpr int kInset = 10, kSymbol = 70;
    const UnitKind &kind = unit_kinds()[page_.kind_];
    const int name = w() * 2 / 5, value_left = x() + name, value_width = w() - name - kSymbol - kInset;
    for (std::size_t i = 0; i < kind.units.size() && i < values_.size(); ++i) {
      const int top = y() + static_cast<int>(i) * kRow;
      if (!n_not_clipped(x(), top, w(), kRow)) continue;
      const bool chosen = static_cast<int>(i) == page_.units_->value();
      const bool over = Ntk::belowmouse() == this && Ntk::event_y() >= top && Ntk::event_y() < top + kRow;
      if (chosen || over)
        N_Theme::fill_rounded(x(), top, w(), kRow - 2, N_Relief::radius(RELIEF_RADIUS_SMALL), N_Relief::color(chosen ? RELIEF_CHOSEN : RELIEF_HOVER));
      const bool copied = copied_ == static_cast<int>(i);
      draw_words(copied ? _("Copied") : _(kind.units[i].name), x() + kInset, top, name - kInset, kRow - 2, RELIEF_TYPE_BODY, RELIEF_TEXT_SECONDARY);
      const std::string text = values_[i] ? with_groups(values_[i]->text(page_.session_.point(), kDigits)) : "–";
      draw_words(text, value_left, top, value_width, kRow - 2, RELIEF_TYPE_LG, RELIEF_TEXT, NTK_ALIGN_RIGHT);
      draw_words(kind.units[i].symbol, value_left + value_width + kInset, top, kSymbol - kInset, kRow - 2, RELIEF_TYPE_BODY, RELIEF_TEXT_SECONDARY);
    }
  }

 private:
  UnitsPage &page_;
  std::vector<std::optional<Real>> values_;
  int copied_ = -1;
};

UnitsPage::UnitsPage(const Session &session) : session_(session) {
  kinds_ = new N_Choice(0, 0, 10, 10);
  for (const UnitKind &kind : unit_kinds()) kinds_->add(nde::for_menu(_(kind.name)).c_str());
  kinds_->on([this] { choose_kind(static_cast<std::size_t>(std::max(kinds_->value(), 0))); });
  amount_ = new Entry([this] { look(); }, [] {});
  units_ = new N_Choice(0, 0, 10, 10);
  units_->on([this] { look(); });
  auto *problem = new N_Box(0, 0, 10, 10);
  problem->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  problem->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  problem->labelcolor(N_Relief::color(RELIEF_TEXT_DANGER));
  problem_ = problem;
  scroll_ = new N_Scroll(0, 0, 10, 10);
  scroll_->type(N_Scroll::VERTICAL);
  scroll_->box(NTK_FLAT_BOX);
  scroll_->color(N_Relief::color(RELIEF_PLANE));
  list_ = new UnitList(*this);
  scroll_->end();
  made();
  choose_kind(0);
  amount_->set("1");
}

void UnitsPage::begin_typing() {
  amount_->take_focus();
  amount_->insert_position(0, amount_->size());  // a new amount takes the place of the old one
}

void UnitsPage::set_kind(std::string_view id) {
  const auto kinds = unit_kinds();
  const auto it = std::ranges::find(kinds, id, [](const UnitKind &kind) { return std::string_view(kind.id); });
  if (it != kinds.end()) choose_kind(static_cast<std::size_t>(it - kinds.begin()));
}

void UnitsPage::choose_kind(std::size_t index) {
  kind_ = index;
  kinds_->value(static_cast<int>(index));
  units_->clear();
  for (const Unit &unit : unit_kinds()[index].units) units_->add(nde::for_menu(_(unit.name)).c_str());
  units_->value(0);
  place();
  look();
}

void UnitsPage::place() {
  constexpr int kEntry = 46, kProblem = 20;
  const int left = x() + kPad, width = w() - 2 * kPad, half = (width - kGap) / 2;
  int at = y() + kGap;
  kinds_->resize(left, at, half, kLine);
  at += kLine + kGap;
  amount_->resize(left, at, half, kEntry);
  units_->resize(left + half + kGap, at, width - half - kGap, kEntry);
  at += kEntry;
  problem_->resize(left, at, width, kProblem);
  at += kProblem;
  scroll_->scroll_to(0, 0);
  scroll_->resize(left, at, width, std::max(y() + h() - kPad - at, 1));
  list_->resize(left, at, width - kBar, static_cast<int>(unit_kinds()[kind_].units.size()) * kRow);
}

void UnitsPage::look() {
  problem_->copy_label("");
  if (amount_->size() == 0) return list_->show_amount(std::nullopt);
  try {
    list_->show_amount(Expression(amount_->value(), session_.comma).value(session_.variables, session_.angle));
  } catch (const CalcError &error) {
    list_->show_amount(std::nullopt);
    problem_->copy_label(error_text(error).c_str());
  }
}

}  // namespace nexo
