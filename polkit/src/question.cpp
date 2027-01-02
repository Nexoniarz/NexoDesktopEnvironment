// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "question.hpp"

#include <NTK/N_Choice.H>

#include <utility>

#include "text.hpp"
#include "i18n.hpp"

namespace nde {

Question::Question(const std::vector<std::string> &places, std::string message, std::vector<std::string> people,
                   std::string cookie)
    : places_(places), people_(std::move(people)), cookie_(std::move(cookie)), form_(_("Password needed"), "nexo-polkit-agent") {
  form_.add_text(printable(message));
  if (people_.size() > 1) {
    who_ = form_.add<N_Choice>(_("Administrator"));
    for (const std::string &name : people_) who_->add(for_menu(printable(name)).c_str(), 0, nullptr);
    who_->value(0);
    who_->on([this] { begin(); });
  }
  password_ = form_.add<N_Secret_Input>(_("Password"));
  form_.add_hint(" ");  // keeps its place
  password_->take_focus();
}

bool Question::ask() {
  if (over_) return false;
  begin();
  form_.run(_("Allow"), [this] {
    answer();
    return false;  // the helper decides when it is over
  });
  helper_.reset();
  return allowed_;
}

void Question::stop() {
  over_ = true;
  form_.hide();
}

std::string Question::person() const { return people_.at(who_ ? static_cast<std::size_t>(who_->value()) : 0); }

void Question::begin() {
  wanted_ = ready_ = answered_ = false;
  password_->value("");
  password_->type(NTK_SECRET_INPUT);
  helper_ = std::make_unique<Helper>(places_, person(), cookie_, [this](const Word &word) { hear(word); });
}

void Question::hear(const Word &word) {
  switch (word.kind) {
    case Word::Kind::AskSecret: return ask_for(word.text, true);
    case Word::Kind::Ask: return ask_for(word.text, false);
    case Word::Kind::Info:
    case Word::Kind::Error: return say(word.text);
    case Word::Kind::Success:
      allowed_ = true;
      return form_.hide();
    case Word::Kind::Failure: break;
  }
  if (answered_) {
    begin();
    return say(_("That was wrong. Try again."));
  }
  // It didn't even ask. Not again by itself: that could go on forever.
  helper_.reset();
  wanted_ = ready_ = false;
  say(_("The password can't be checked: polkit's helper is missing or refuses."));
}

void Question::ask_for(const std::string &prompt, bool secret) {
  wanted_ = true;
  // Something else than the usual question, such as for a code.
  if (answered_ || !secret) say(prompt);
  password_->type(secret ? NTK_SECRET_INPUT : NTK_NORMAL_INPUT);
  password_->redraw();
  if (ready_) answer();
}

void Question::answer() {
  if (!helper_) return begin();
  ready_ = !wanted_;
  if (ready_) return;
  wanted_ = false;
  answered_ = true;
  say(_("Checking…"));
  helper_->answer(password_->value());
  password_->value("");
}

void Question::say(const std::string &text) { form_.hint(printable(text)); }

}  // namespace nde
