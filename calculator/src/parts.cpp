// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "parts.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>

#include "i18n.hpp"
#include "text.hpp"

namespace nexo {

std::string error_text(const CalcError &error) {
  switch (error.problem) {
    case Problem::Syntax: return _("This can't be read");
    case Problem::UnknownName: return nde::format(_("\"%s\" isn't known, or can't have a value of its own"), nde::printable(error.name));
    case Problem::Arguments: return nde::format(_("\"%s\" needs another number of values"), error.name);
    case Problem::DivisionByZero: return _("Division by zero");
    case Problem::OutOfDomain: return error.name.empty() ? _("This has no result") : nde::format(_("\"%s\" has no result for this"), error.name);
    case Problem::TooLarge: return _("This gets too large");
    case Problem::WholeNumbersOnly: return _("Only for whole numbers");
    case Problem::TooDeep: return _("This is too long");
  }
  return {};
}

std::string with_groups(const std::string &number) {
  constexpr std::size_t kGroup = 3, kLeast = 5;  // four digits are read well without
  const std::size_t first = number.starts_with('-') ? 1 : 0;
  std::size_t end = first;
  while (end < number.size() && number[end] >= '0' && number[end] <= '9') ++end;
  if (end - first < kLeast) return number;
  std::string out = number.substr(0, first);
  for (std::size_t i = first; i < end; ++i) {
    if (i > first && (end - i) % kGroup == 0) out += "\u202F";
    out += number[i];
  }
  return out + number.substr(end);
}

void draw_words(const std::string &text, int x, int y, int w, int h, Relief_Type type, Relief_Role role, N_Align align) {
  const Relief_Type_Style style = N_Relief::type(type);
  constexpr int kBold = 600;
  n_font(style.weight >= kBold ? NTK_HELVETICA_BOLD : NTK_HELVETICA, style.size);
  n_color(N_Relief::color(role));
  n_draw(nde::shortened(text, w).c_str(), x, y, w, h, static_cast<N_Align>(align | NTK_ALIGN_INSIDE), nullptr, 0);
}

// --- the entry ---------------------------------------------------------------------

Entry::Entry(std::function<void()> changed, std::function<void()> entered)
    : N_Input(0, 0, 10, 10), changed_(std::move(changed)), entered_(std::move(entered)) {
  textsize(N_Relief::type(RELIEF_TYPE_XL).size);
  constexpr int kLongest = 2000;  // bytes; the same as the readers take
  maximum_size(kLongest);
  when(NTK_WHEN_CHANGED);
  on([this] { changed_(); });
}

void Entry::begin_anew(std::string_view typed) {
  if (!done_) return;
  done_ = false;
  constexpr std::array<std::string_view, 17> kGoOn{"+", "-", "*", "/", "^", "%", "!", "²", "³", "×", "÷", "−", "&", "|", "<", ">", " "};
  const bool goes_on = std::ranges::any_of(kGoOn, [typed](std::string_view sign) { return typed.starts_with(sign); });
  value(goes_on ? "ans" : "");
  insert_position(size());
}

void Entry::put(std::string_view text) {
  begin_anew(text);
  const std::string whole(text);
  replace(insert_position(), mark(), whole.c_str(), static_cast<int>(whole.size()));
  changed_();
  take_focus();
}

void Entry::set(const std::string &text) {
  done_ = false;
  value(text.c_str());
  insert_position(size());
  changed_();
}

void Entry::back() {
  done_ = false;
  if (insert_position() != mark()) cut();
  else cut(-1);
  changed_();
  take_focus();
}

// Fields of text take Ctrl+H for a backspace, but here it is the history.
bool Entry::event_is_for_window(int key) { return Ntk::event_state(NTK_CTRL) != 0 && key == 'h'; }

bool Entry::press_key() {
  const int key = Ntk::event_key();
  if (key == NTK_Enter || key == NTK_KP_Enter) {
    entered_();
    return true;
  }
  if (key == NTK_Escape) {
    if (size() == 0) return false;
    set("");
    return true;
  }
  if (Ntk::event_state(NTK_CTRL) && key == 'c' && insert_position() == mark() && result_) {
    const std::string text = result_();
    if (!text.empty()) Ntk::copy(text.c_str(), static_cast<int>(text.size()), 1);
    return true;
  }
  const std::string_view typed(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length()));
  constexpr unsigned char kDelete = 0x7F;
  if (Ntk::event_state(NTK_CTRL | NTK_ALT | NTK_META) == 0 && !typed.empty() && static_cast<unsigned char>(typed[0]) > ' ' &&
      static_cast<unsigned char>(typed[0]) != kDelete)
    begin_anew(typed);
  else if (typed.empty() == false || key == NTK_Left || key == NTK_Right || key == NTK_Home || key == NTK_End)
    done_ = false;
  return false;
}

int Entry::handle(int event) {
  if (event == NTK_KEYBOARD && event_is_for_window(Ntk::event_key())) return 0;
  if (event == NTK_KEYBOARD && press_key()) return 1;
  if (event == NTK_PASTE && done_) {
    done_ = false;
    value("");
  }
  if (event == NTK_PUSH) done_ = false;
  return N_Input::handle(event);
}

// --- keys --------------------------------------------------------------------------

Keypad::Keypad(Entry &entry, int columns, const std::vector<Key> &keys) : N_Group(0, 0, 10, 10), columns_(columns) {
  for (const Key &key : keys) {
    auto *button = new N_Button(0, 0, 10, 10);
    button->copy_label(key.label.c_str());
    button->labelsize(N_Relief::type(RELIEF_TYPE_LG).size);
    button->visible_focus(0);
    N_Relief::style(button, key.style);
    if (!key.tip.empty()) button->copy_tooltip(key.tip.c_str());
    if (key.run) button->on(key.run);
    else button->on([&entry, text = key.text] { entry.put(text); });
    buttons_.push_back(button);
    spans_.push_back(key.span);
  }
  end();
}

void Keypad::resize(int x, int y, int w, int h) {
  N_Widget::resize(x, y, w, h);
  constexpr int kBetween = 5;
  int all = 0;
  for (const int span : spans_) all += span;
  const int rows = (all + columns_ - 1) / columns_;
  int cell = 0;
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    const int column = cell % columns_, row = cell / columns_;
    const int left = x + column * (w + kBetween) / columns_, right = x + (column + spans_[i]) * (w + kBetween) / columns_ - kBetween;
    const int top = y + row * (h + kBetween) / rows, bottom = y + (row + 1) * (h + kBetween) / rows - kBetween;
    buttons_[i]->resize(left, top, std::max(right - left, 1), std::max(bottom - top, 1));
    cell += spans_[i];
  }
  redraw();
}

// --- the result --------------------------------------------------------------------

Result::Result() : N_Widget(0, 0, 10, 10) { copy_tooltip(_("Click to copy")); }

void Result::show_value(const std::string &value, const std::string &copied, const std::string &note, bool sure) {
  value_ = value, copied_ = copied, note_ = note, sure_ = sure;
  copy_label(value.c_str());  // what screen readers say
  redraw();
}

void Result::show_problem(const std::string &text) { show_value({}, {}, text, true); }

int Result::handle(int event) {
  if (event == NTK_ENTER || event == NTK_LEAVE || event == NTK_PUSH) return 1;
  if (event == NTK_RELEASE && Ntk::event_inside(this) && !copied_.empty()) {
    Ntk::copy(copied_.c_str(), static_cast<int>(copied_.size()), 1);
    note_ = _("Copied");
    redraw();
    return 1;
  }
  return N_Widget::handle(event);
}

void Result::draw() {
  constexpr int kNote = 22, kLeast = 11;
  n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
  int size = N_Relief::type(RELIEF_TYPE_3XL).size;
  n_font(NTK_HELVETICA, size);
  while (size > kLeast && n_width(value_.c_str()) > w()) n_font(NTK_HELVETICA, --size);
  n_color(N_Relief::color(sure_ ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
  n_draw(nde::shortened(value_, w()).c_str(), x(), y(), w(), h() - kNote, NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE, nullptr, 0);
  draw_words(note_, x(), y() + h() - kNote, w(), kNote, RELIEF_TYPE_LABEL, value_.empty() ? RELIEF_TEXT_DANGER : RELIEF_TEXT_SECONDARY, NTK_ALIGN_RIGHT);
}

// --- pages -------------------------------------------------------------------------

void Page::made() {
  end();
  resizable(nullptr);
  made_ = true;
}

void Page::resize(int x, int y, int w, int h) {
  N_Widget::resize(x, y, w, h);
  if (made_) place();
  redraw();
}

}  // namespace nexo
