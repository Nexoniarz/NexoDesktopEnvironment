// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>

#include "i18n.hpp"
#include "pages.hpp"

namespace nexo {

namespace {

struct Base {
  int base;
  const char *name;
};
constexpr std::array<Base, 4> kBases{{{16, "HEX"}, {10, "DEC"}, {8, "OCT"}, {2, "BIN"}}};
constexpr std::array<int, 4> kWidths{64, 32, 16, 8};
constexpr int kBaseLine = 28, kBitRow = 34, kBitsInRow = 16;

}  // namespace

// The value in all bases; a click on one makes it the one that is written in.
class ProgrammerPage::Lines : public N_Widget {
 public:
  explicit Lines(ProgrammerPage &page) : N_Widget(0, 0, 10, 10), page_(page) {}

  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE || event == NTK_MOVE) {
      redraw();
      return 1;
    }
    if (event == NTK_PUSH) return 1;
    if (event == NTK_RELEASE && Ntk::event_inside(this)) {
      const auto line = static_cast<std::size_t>((Ntk::event_y() - y()) / kBaseLine);
      if (line < kBases.size()) page_.choose_base(kBases[line].base);
      page_.entry_->take_focus();
      return 1;
    }
    return N_Widget::handle(event);
  }

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    constexpr int kName = 56, kInset = 10;
    for (std::size_t i = 0; i < kBases.size(); ++i) {
      const int top = y() + static_cast<int>(i) * kBaseLine;
      const bool chosen = kBases[i].base == page_.base_;
      const bool over = Ntk::belowmouse() == this && Ntk::event_y() >= top && Ntk::event_y() < top + kBaseLine;
      if (chosen || over)
        N_Theme::fill_rounded(x(), top, w(), kBaseLine - 2, N_Relief::radius(RELIEF_RADIUS_SMALL), N_Relief::color(chosen ? RELIEF_CHOSEN : RELIEF_HOVER));
      draw_words(kBases[i].name, x() + kInset, top, kName, kBaseLine - 2, RELIEF_TYPE_STRONG, chosen ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY);
      const std::string text = bits_text(page_.value_, kBases[i].base, page_.word_, " ");
      const int room = w() - kName - 2 * kInset;
      int size = N_Relief::type(RELIEF_TYPE_LG).size;
      constexpr int kLeast = 7;
      n_font(NTK_COURIER, size);
      while (size > kLeast && n_width(text.c_str()) > room) n_font(NTK_COURIER, --size);
      n_color(N_Relief::color(RELIEF_TEXT));
      n_draw(text.c_str(), x() + kName + kInset, top, room, kBaseLine - 2, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP, nullptr, 0);
    }
  }

 private:
  ProgrammerPage &page_;
};

// Every bit, the first at the lower right; a click turns it over.
class ProgrammerPage::Bits : public N_Widget {
 public:
  explicit Bits(ProgrammerPage &page) : N_Widget(0, 0, 10, 10), page_(page) {}
  int rows() const { return (page_.word_.bits + kBitsInRow - 1) / kBitsInRow; }

  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE) return 1;
    if (event == NTK_PUSH) {
      for (int bit = 0; bit < page_.word_.bits; ++bit) {
        const N_Rect r = place_of(bit);
        if (!Ntk::event_inside(r.x(), r.y(), r.w(), r.h())) continue;
        page_.take(page_.value_ ^ (std::uint64_t{1} << bit));
        break;
      }
      page_.entry_->take_focus();
      return 1;
    }
    return N_Widget::handle(event);
  }

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    constexpr int kNumber = 14;
    const Relief_Type_Style caption = N_Relief::type(RELIEF_TYPE_CAPTION);
    for (int bit = 0; bit < page_.word_.bits; ++bit) {
      const N_Rect r = place_of(bit);
      const bool on = (page_.value_ >> bit & 1U) != 0;
      N_Theme::fill_rounded(r.x() + 1, r.y(), r.w() - 2, r.h() - kNumber, N_Relief::radius(RELIEF_RADIUS_SMALL) / 2.0, N_Relief::color(on ? RELIEF_ACCENT : RELIEF_WELL));
      n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
      n_color(N_Relief::color(on ? RELIEF_ON_ACCENT : RELIEF_TEXT_SECONDARY));
      n_draw(on ? "1" : "0", r.x(), r.y(), r.w(), r.h() - kNumber, NTK_ALIGN_CENTER, nullptr, 0);
      if (bit % 4 != 0) continue;
      n_font(NTK_HELVETICA, caption.size - 2);
      n_color(N_Relief::color(RELIEF_TEXT_MUTED));
      n_draw(std::to_string(bit).c_str(), r.x(), r.y() + r.h() - kNumber, r.w(), kNumber, NTK_ALIGN_CENTER, nullptr, 0);
    }
  }

 private:
  N_Rect place_of(int bit) const {
    constexpr int kGroupGap = 8, kGroups = 3;
    const int row = rows() - 1 - bit / kBitsInRow, column = kBitsInRow - 1 - bit % kBitsInRow;
    const int width = (w() - kGroups * kGroupGap) / kBitsInRow;
    return {x() + column * width + column / 4 * kGroupGap, y() + row * kBitRow, width, kBitRow - 2};
  }

  ProgrammerPage &page_;
};

ProgrammerPage::ProgrammerPage() {
  width_ = new N_Segmented(0, 0, 10, 10);
  for (const int bits : kWidths) width_->add((std::to_string(bits) + " bit").c_str());
  width_->visible_focus(0);
  width_->value(0);
  width_->on([this] {
    word_.bits = kWidths[static_cast<std::size_t>(std::clamp(width_->value(), 0, 3))];
    value_ &= word_.mask();
    ans_ &= word_.mask();
    look();
    place();
    redraw();
  });
  entry_ = new Entry([this] { look(); }, [this] { enter(); });
  entry_->textfont(NTK_COURIER);
  entry_->copy_tooltip(_("0x, 0o and 0b begin numbers of other bases; & | ^ ~ << >> are for bits"));
  entry_->on_copy([this] { return bits_text(value_, base_, word_); });
  lines_ = new Lines(*this);
  auto *problem = new N_Box(0, 0, 10, 10);
  problem->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  problem->labelcolor(N_Relief::color(RELIEF_TEXT_DANGER));
  problem->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  problem_ = problem;
  bits_ = new Bits(*this);
  const auto digit = [](const char *label) { return Key{label, label, {}, RELIEF_STYLE_KEY}; };
  const std::vector<Key> keys{digit("A"), {"AND", " and "}, {"OR", " or "}, {"(", "("}, {")", ")"},
                              {"AC", "", [this] { entry_->set(""); }, RELIEF_STYLE_QUIET, 1, _("Clear")}, {"⌫", "", [this] { entry_->back(); }},
                              digit("B"), {"XOR", " xor "}, {"NOT", "not "}, digit("7"), digit("8"), digit("9"), {"÷", "÷"},
                              digit("C"), {"<<", " << "}, {">>", " >> "}, digit("4"), digit("5"), digit("6"), {"×", "×"},
                              digit("D"), {"mod", " mod "}, {"ans", "ans", {}, RELIEF_STYLE_QUIET, 1, _("The last result")},
                              digit("1"), digit("2"), digit("3"), {"−", "−"},
                              digit("E"), digit("F"), digit("00"), digit("0"),
                              {"=", "", [this] { enter(); entry_->take_focus(); }, RELIEF_STYLE_PRIMARY, 2}, {"+", "+"}};
  constexpr int kColumns = 7;
  keys_ = new Keypad(*entry_, kColumns, keys);
  made();
  fit_keys();
}

void ProgrammerPage::set(int base, int bits) {
  if (std::ranges::find(kBases, base, &Base::base) != kBases.end()) base_ = base;
  if (const auto it = std::ranges::find(kWidths, bits); it != kWidths.end()) {
    word_.bits = bits;
    width_->value(static_cast<int>(it - kWidths.begin()));
  }
  fit_keys();
}

void ProgrammerPage::fit_keys() {
  for (int i = 0; i < keys_->children(); ++i) {
    N_Widget *key = keys_->child(i);
    const std::string_view label = key->label();
    const char c = label[0];
    const bool number = c >= '0' && c <= '9', letter = label.size() == 1 && c >= 'A' && c <= 'F';
    if (!number && !letter) continue;
    if ((number ? c - '0' : c - 'A' + 10) < base_) key->activate();
    else key->deactivate();
  }
}

void ProgrammerPage::place() {
  constexpr int kEntry = 46, kProblem = 20;
  const int left = x() + kPad, width = w() - 2 * kPad;
  int at = y() + kGap;
  const auto put = [&](N_Widget *widget, int height, int gap) {
    widget->resize(left, at, width, height);
    at += height + gap;
  };
  put(width_, kLine, kGap);
  width_->N_Widget::size(std::min(width, 360), kLine);
  put(entry_, kEntry, 2);
  put(problem_, kProblem, 2);
  put(lines_, static_cast<int>(kBases.size()) * kBaseLine, kGap);
  put(bits_, bits_->rows() * kBitRow, kGap);
  keys_->resize(left, at, width, std::max(y() + h() - kPad - at, 1));
}

void ProgrammerPage::look() {
  problem_->copy_label("");
  if (entry_->size() == 0) value_ = 0;
  else {
    try {
      value_ = calculate_bits(entry_->value(), base_, word_, ans_);
    } catch (const CalcError &) {
      return;  // it isn't finished
    }
  }
  lines_->redraw();
  bits_->redraw();
}

void ProgrammerPage::enter() {
  if (entry_->size() == 0) return;
  try {
    value_ = ans_ = calculate_bits(entry_->value(), base_, word_, ans_);
    entry_->value(bits_text(value_, base_, word_).c_str());
    entry_->insert_position(entry_->size());
    entry_->done();
    lines_->redraw();
    bits_->redraw();
  } catch (const CalcError &error) {
    problem_->copy_label(error_text(error).c_str());
    if (error.problem == Problem::Syntax) entry_->insert_position(static_cast<int>(error.at));
  }
}

void ProgrammerPage::take(std::uint64_t value) { entry_->set(bits_text(value, base_, word_)); }

void ProgrammerPage::choose_base(int base) {
  if (base == base_) return;
  const bool empty = entry_->size() == 0;
  base_ = base;
  fit_keys();
  if (!empty) take(value_);
  lines_->redraw();
}

}  // namespace nexo
