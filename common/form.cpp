// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "form.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Grid.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Return_Button.H>
#include <NTK/N_Scroll.H>
#include <NTK/Ntk.H>

#include "i18n.hpp"
#include "quit_signals.hpp"

namespace nde {

namespace {

constexpr int kLeastWidth = 480;  // room to type an address, however short the names are
constexpr int kEdge = 20, kNameGap = 16;

}  // namespace

Form::Form(const char *title, const char *name) : N_Double_Window(kLeastWidth, 0) {
  copy_label(title);
  xclass(name);
  set_modal();
  callback([](N_Widget *form, void *) { form->hide(); });
}

void Form::add_text(const std::string &text) {
  auto *box = new N_Text(text.c_str());
  box->labelfont(NTK_HELVETICA_BOLD);
  lines_.push_back({nullptr, box});
}

void Form::add_hint(const std::string &text) {
  hint_ = new N_Text(text.c_str());
  lines_.push_back({nullptr, hint_});
}

void Form::hint(const std::string &text) {
  if (hint_) hint_->label(text.c_str());
}

void Form::add_line(const char *name, N_Widget *field) {
  auto *box = new N_Box(0, 0, 0, 0, name);
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  lines_.push_back({box, field});
}

// The lines in a table that scrolls when it has to.
N_Widget *Form::make_lines() {
  auto *scroll = new N_Scroll(0, 0, 0, 0);
  scroll->type(N_Scroll::VERTICAL);
  scroll->box(NTK_NO_BOX);
  auto *table = new N_Grid(0, 0, 0, 0);
  table->layout(static_cast<int>(lines_.size()), 2, 0, N_Relief::space(10));
  table->fit_all();
  table->col_gap(0, kNameGap);
  table->col_weight(0, 0);  // the names take what they need, the fields the rest
  int row = 0;
  for (const Line &line : lines_) {
    if (line.name) {
      table->add(line.name);
      table->widget(line.name, row, 0);
    }
    table->add(line.field);
    if (line.name) table->widget(line.field, row, 1);
    else table->widget(line.field, row, 0, 1, 2);
    ++row;
  }
  table->end();
  scroll->end();
  scroll->content(table);
  return scroll;
}

N_Widget *Form::make_keys(const char *accept, const std::function<bool()> &good) {
  auto *keys = new N_Row;
  keys->space();
  auto *no = new N_Button(0, 0, 0, 0, _("Cancel"));
  no->on([this] { hide(); });
  auto *yes = new N_Return_Button(0, 0, 0, 0, accept);
  yes->on([this, good] {
    if (!good()) return;
    accepted_ = true;
    hide();
  });
  keys->end();
  return keys;
}

bool Form::run(const char *accept, const std::function<bool()> &good) {
  N_Widget *focus = Ntk::focus();
  auto *page = new N_Column(N_Relief::space(16));
  page->margin(kEdge);
  page->grow(make_lines());
  make_keys(accept, good);
  page->end();
  end();
  content(page);
  fit();
  if (focus && contains(focus)) focus->take_focus();  // moving it into the table has taken it away
  show();
  run_dialog(*this);
  return accepted_;
}

}  // namespace nde
