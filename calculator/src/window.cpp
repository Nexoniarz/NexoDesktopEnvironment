// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "window.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Segmented.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <charconv>
#include <clocale>
#include <cstdio>
#include <sstream>

#include "i18n.hpp"
#include "lines.hpp"

namespace nexo {

namespace {

constexpr int kWidth = 760, kHeight = 680, kLeastWidth = 460, kLeastHeight = 600;
constexpr int kBar = 52, kKey = 36, kEdge = 12, kGap = 8;
constexpr const char *kFile = "calculator.conf";
constexpr std::string_view kFunction = "function";  // and its number

}  // namespace

bool locale_has_comma() { return std::localeconv()->decimal_point[0] == ','; }

CalculatorWindow::CalculatorWindow() : N_Double_Window(kWidth, kHeight), settings_([this] { redraw(); }) {
  xclass("nexo-calculator");
  copy_label(_("Calculator"));
  color(N_Relief::color(RELIEF_PLANE));
  session_.comma = locale_has_comma();
  choice_ = new N_Segmented(0, 0, 10, 10);
  for (const char *name : {_("Calculator"), _("Programmer"), _("Graph"), _("Units")}) choice_->add(name);
  choice_->visible_focus(0);
  choice_->on([this] { show_page(choice_->value()); });
  past_ = new N_Button(0, 0, 10, 10);
  past_->copy_label(_("History"));
  past_->visible_focus(0);
  past_->on([this] { calculator_->show_past(!calculator_->shows_past()); });
  pages_ = {calculator_ = new CalculatorPage(session_), programmer_ = new ProgrammerPage, graph_ = new GraphPage(session_), units_ = new UnitsPage(session_)};
  end();
  size_range(kLeastWidth, kLeastHeight);
  resizable(this);
  read_options();
  place();
  show_page(page_);
}

CalculatorWindow::~CalculatorWindow() { save_options(); }

void CalculatorWindow::read_options() {
  const auto number = [](const std::string &text) {
    int value = -1;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() ? value : -1;
  };
  int base = 0, bits = 0;
  nde::read_lines(nde::config_file(kFile), [&](std::string_view name, const std::string &value) {
    if (name == "page") page_ = std::clamp(number(value), 0, static_cast<int>(pages_.size()) - 1);
    else if (name == "angle") calculator_->set_angle(static_cast<Angle>(std::clamp(number(value), 0, static_cast<int>(Angle::Gradians))));
    else if (name == "history") calculator_->show_past(value != "0");
    else if (name == "base") base = number(value);
    else if (name == "bits") bits = number(value);
    else if (name == "units") units_->set_kind(value);
    else if (name.starts_with(kFunction) && name.size() == kFunction.size() + 1) {
      const std::size_t index = static_cast<std::size_t>(name.back() - '1');
      if (index < GraphPage::kCurves) graph_->set_function(index, value);
    }
  });
  programmer_->set(base, bits);
}

void CalculatorWindow::save_options() const {
  std::ostringstream out;
  out << "page=" << page_ << "\nangle=" << static_cast<int>(session_.angle) << "\nhistory=" << calculator_->shows_past()
      << "\nbase=" << programmer_->base() << "\nbits=" << programmer_->bits() << "\nunits=" << units_->kind() << '\n';
  for (std::size_t i = 0; i < GraphPage::kCurves; ++i) {
    std::string text = graph_->function(i);
    std::erase_if(text, [](char c) { return c == '\n' || c == '\r'; });
    if (!text.empty()) out << kFunction << i + 1 << '=' << text << '\n';
  }
  if (!nde::write_file(nde::config_file(kFile), out.str())) std::fputs("nexo-calculator: the options can't be saved\n", stderr);
}

void CalculatorWindow::place() {
  constexpr int kPast = 110, kMostChoice = 460;
  const int top = (kBar - kKey) / 2;
  past_->resize(w() - kEdge - kPast, top, kPast, kKey);
  choice_->resize(kEdge, top, std::min(kMostChoice, past_->x() - kGap - kEdge), kKey);
  for (Page *page : pages_) page->resize(0, kBar, w(), h() - kBar);
}

void CalculatorWindow::resize(int x, int y, int w, int h) {
  N_Double_Window::resize(x, y, w, h);
  if (pages_[0]) place();
}

void CalculatorWindow::show_page(int index) {
  page_ = std::clamp(index, 0, static_cast<int>(pages_.size()) - 1);
  choice_->value(page_);
  for (Page *page : pages_) page->hide();
  pages_[static_cast<std::size_t>(page_)]->show();
  if (page_ == 0) past_->show();
  else past_->hide();
  pages_[static_cast<std::size_t>(page_)]->begin_typing();
  redraw();
}

int CalculatorWindow::handle(int event) {
  if (event == NTK_KEYBOARD && Ntk::event_state(NTK_CTRL) != 0) {
    const int key = Ntk::event_key();
    if (key >= '1' && key < '1' + static_cast<int>(pages_.size())) {
      show_page(key - '1');
      return 1;
    }
    if (key == 'w' || key == 'q') {
      hide();
      return 1;
    }
    if (key == 'h' && page_ == 0) {
      calculator_->show_past(!calculator_->shows_past());
      return 1;
    }
  }
  return N_Double_Window::handle(event);
}

}  // namespace nexo
