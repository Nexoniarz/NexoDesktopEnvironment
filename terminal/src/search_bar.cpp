// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "search_bar.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>

#include "i18n.hpp"

namespace nexo {

namespace {
constexpr int kGap = 8, kKey = 32;
}

SearchBar::SearchBar(int x, int y, Host host) : N_Double_Window(x, y, kWidth, kHeight), host_(std::move(host)) {
  box(NTK_FLAT_BOX);
  color(N_Relief::color(RELIEF_PLANE));
  const int keys = 3 * (kKey + 4);
  text_ = new N_Input(kGap, kGap, kWidth - 2 * kGap - keys, kKey);
  text_->copy_tooltip(_("Search the text"));
  text_->when(NTK_WHEN_CHANGED);
  text_->on([this] {
    if (*text_->value()) look(true, true);
  });
  const auto add = [&](int i, const char *label, const char *tip, std::function<void()> run) {
    auto *key = new N_Button(kWidth - kGap - (3 - i) * (kKey + 4) + 4, kGap, kKey, kKey);
    key->label(label);
    key->copy_tooltip(tip);
    key->clear_visible_focus();
    key->on(std::move(run));
  };
  add(0, "@8>", _("Further up"), [this] { look(true); });
  add(1, "@2>", _("Further down"), [this] { look(false); });
  add(2, "@1+", _("Close"), [this] { host_.closed(); });
  end();
  hide();
}

void SearchBar::open() {
  show();
  text_->take_focus();
  text_->insert_position(text_->size(), 0);
}

void SearchBar::look(bool backwards, bool anew) {
  const bool found = host_.find(text_->value(), backwards, anew);
  text_->textcolor(N_Relief::color(found ? RELIEF_TEXT : RELIEF_TEXT_DANGER));
  text_->redraw();
}

int SearchBar::handle(int event) {
  if (event == NTK_KEYDOWN || event == NTK_SHORTCUT) {
    if (Ntk::event_key() == NTK_Escape) {
      host_.closed();
      return 1;
    }
    if (Ntk::event_key() == NTK_Enter || Ntk::event_key() == NTK_KP_Enter) {
      look(!Ntk::event_shift());
      return 1;
    }
  }
  return N_Double_Window::handle(event);
}

}  // namespace nexo
