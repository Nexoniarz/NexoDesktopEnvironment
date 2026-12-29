// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "form.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Return_Button.H>
#include <NTK/Ntk.H>

#include "fit.hpp"
#include "i18n.hpp"

namespace nde {

Form::Form(const char *title, const char *name) : N_Double_Window(kWidth, 100) {
  copy_label(title);
  xclass(name);
  set_modal();
  callback([](N_Widget *form, void *) { form->hide(); });
}

void Form::add_text(const std::string &text) { add_line(kLine, text, NTK_HELVETICA_BOLD); }

void Form::add_hint(const std::string &text, int lines) {
  constexpr int kMore = 18;  // for each line after the first
  hint_ = add_line(kLine + (lines - 1) * kMore, text, NTK_HELVETICA);
}

void Form::hint(const std::string &text) {
  if (hint_) hint_->copy_label(text.c_str());
}

void Form::add_name(const char *name) {
  auto *box = new N_Box(kEdge, below_, kName, kLine);
  box->copy_label(name);
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
}

bool Form::run(const char *accept, const std::function<bool()> &good) {
  below_ += kGap;
  auto *yes = new N_Return_Button(kWidth - kEdge - kKeyWidth, below_, kKeyWidth, kLine);
  yes->copy_label(accept);
  yes->on([this, good] {
    if (!good()) return;
    accepted_ = true;
    hide();
  });
  auto *no = new N_Button(kWidth - kEdge - 2 * kKeyWidth - kGap, below_, kKeyWidth, kLine);
  no->copy_label(_("Cancel"));
  no->on([this] { hide(); });
  end();
  constexpr int kFoot = kGap + kLine + kEdge;  // the two keys can always be seen
  fit_contents(*this, below_ + kLine + kEdge, kFoot);
  show();
  while (shown()) Ntk::wait();
  return accepted_;
}

N_Box *Form::add_line(int height, const std::string &text, N_Font font) {
  auto *box = new N_Box(kEdge, below_, kWidth - 2 * kEdge, height);
  box->copy_label(text.c_str());
  box->labelfont(font);
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
  below_ += height + kGap;
  return box;
}

}  // namespace nde
