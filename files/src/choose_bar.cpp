// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "choose_bar.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <utility>

#include "i18n.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kGap = 10;

const char *usual_word(nde::FileQuestion::Kind kind) {
  if (kind == nde::FileQuestion::Kind::Save) return _("Save");
  return kind == nde::FileQuestion::Kind::Folder ? _("Choose") : _("Open");
}

int width_of(const N_Button &key) {
  constexpr int kPad = 20, kLeast = 100, kMost = 240;
  n_font(key.labelfont(), key.labelsize());
  return std::clamp(static_cast<int>(std::ceil(n_width(key.label()))) + 2 * kPad, kLeast, kMost);
}

}  // namespace

ChooseBar::ChooseBar(const nde::FileQuestion &question, Host host) : N_Group(0, 0, 10, 10) {
  if (question.kind == nde::FileQuestion::Kind::Save) {
    name_ = new N_Input(0, 0, 10, kKey);
    name_->tooltip(_("Name of the file"));
    name_->value(question.name.c_str());
    name_->when(NTK_WHEN_ENTER_KEY_ALWAYS);
    name_->on(host.accept);
  }
  if (!question.filters.empty()) {
    filter_ = new N_Choice(0, 0, 10, kKey);
    for (const auto &filter : question.filters) {
      const std::string shown = nde::for_menu(nde::printable(filter.name));
      filter_->add(shown.empty() ? "*" : shown.c_str());
    }
    filter_->value(static_cast<int>(std::min(question.filter, question.filters.size() - 1)));
    filter_->on(std::move(host.filter_changed));
  }
  cancel_ = new N_Button(0, 0, 10, kKey, _("Cancel"));
  cancel_->on(std::move(host.cancel));
  accept_ = new N_Button(0, 0, 10, kKey);
  accept_->copy_label(question.accept.empty() ? usual_word(question.kind) : nde::printable(question.accept).c_str());
  N_Relief::style(accept_, RELIEF_STYLE_PRIMARY);
  accept_->on(std::move(host.accept));
  end();
  resizable(nullptr);
}

int ChooseBar::height() const { return kKey + kGap + (name_ ? kKey + kGap : 0); }

std::string ChooseBar::name() const { return name_ ? name_->value() : ""; }

void ChooseBar::name(const std::string &name) {
  if (name_) name_->value(name.c_str());
}

void ChooseBar::edit_name() {
  if (!name_) return;
  name_->take_focus();
  name_->insert_position(static_cast<int>(std::filesystem::path(name_->value()).stem().string().size()), 0);
}

std::size_t ChooseBar::filter() const { return filter_ ? static_cast<std::size_t>(std::max(filter_->value(), 0)) : 0; }

void ChooseBar::can_accept(bool can) { can ? accept_->activate() : accept_->deactivate(); }

void ChooseBar::resize(int px, int py, int pw, int ph) {
  N_Widget::resize(px, py, pw, ph);
  if (name_) name_->resize(px, py, pw, kKey);
  const int top = name_ ? py + kKey + kGap : py, accept = width_of(*accept_), cancel = width_of(*cancel_);
  accept_->resize(px + pw - accept, top, accept, kKey);
  cancel_->resize(accept_->x() - kGap - cancel, top, cancel, kKey);
  constexpr int kWidest = 320;
  if (filter_) filter_->resize(px, top, std::clamp(cancel_->x() - 2 * kGap - px, 10, kWidest), kKey);
}

}  // namespace nexo
