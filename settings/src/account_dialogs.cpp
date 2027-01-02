// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "account_dialogs.hpp"

#include <NTK/N_Choice.H>
#include <NTK/N_Input.H>
#include <NTK/N_Secret_Input.H>
#include <pwd.h>

#include <algorithm>
#include <string_view>

#include "form.hpp"
#include "i18n.hpp"
#include "passwords.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr const char *kProgram = "nexo-settings";
constexpr std::size_t kLongestPassword = 500;  // PAM takes 512 bytes, with the end

// "" if there is nothing against it. The system may still have rules of its own.
std::string wrong_with_password(const std::string &password, const std::string &again) {
  if (password.empty()) return _("The password is missing.");
  if (password.size() > kLongestPassword || std::ranges::any_of(password, [](char c) { return static_cast<unsigned char>(c) < ' '; }))
    return _("The password is too long, or has signs that can't be typed at the login screen.");
  return password == again ? "" : _("The passwords aren't the same.");
}

// The system keeps it between colons and commas, on one line.
std::string wrong_with_shown(std::string_view name) {
  const bool good = std::ranges::none_of(name, [](char c) { return c == ':' || c == ',' || static_cast<unsigned char>(c) < ' '; });
  return good ? "" : _("The name can't have colons or commas.");
}

}  // namespace

std::optional<NewAccount> ask_new_account() {
  N_Group::current(nullptr);
  nde::Form form(_("Add somebody"), kProgram);
  auto *shown = form.add<N_Input>(_("Name"));
  auto *name = form.add<N_Input>(_("To log in with"));
  name->copy_tooltip(_("Small letters and digits. It can't be changed here later."));
  auto *password = form.add<N_Secret_Input>(_("Password"));
  auto *again = form.add<N_Secret_Input>(_("Once more"));
  auto *kind = form.add<N_Choice>(_("Kind"));
  // TRANSLATORS: kinds of accounts
  for (const char *one : {_("Standard"), _("Administrator")}) kind->add(one);
  kind->value(0);
  form.add_hint(_("Administrators can change everything on this computer."));
  std::string suggested;
  shown->when(NTK_WHEN_CHANGED);
  shown->on([&suggested, shown, name] {
    if (name->value() != suggested) return;  // the user has another idea
    suggested = suggested_login_name(nde::plain(shown->value()));
    name->value(suggested.c_str());
  });
  shown->take_focus();
  NewAccount out;
  if (!form.run(_("Add"), [&] {
        out = {.name = name->value(), .shown = shown->value(), .password = password->value(), .administrator = kind->value() == 1};
        std::string wrong = wrong_with_shown(out.shown);
        if (wrong.empty() && !good_login_name(out.name)) wrong = _("The name to log in with has small letters from a to z, digits, \"-\" and \"_\", and begins with a letter.");
        if (wrong.empty() && getpwnam(out.name.c_str())) wrong = _("There is already somebody with this name to log in with.");
        if (wrong.empty()) wrong = wrong_with_password(out.password, again->value());
        form.hint(wrong);
        return wrong.empty();
      }))
    return std::nullopt;
  return out;
}

std::optional<NewPassword> ask_new_password(const std::string &whose) {
  N_Group::current(nullptr);
  nde::Form form(_("Change the password"), kProgram);
  if (!whose.empty()) form.add_text(whose);
  auto *old = whose.empty() ? form.add<N_Secret_Input>(_("Current password")) : nullptr;
  auto *wanted = form.add<N_Secret_Input>(_("New password"));
  auto *again = form.add<N_Secret_Input>(_("Once more"));
  form.add_hint(whose.empty() ? _("It is for logging in and for the locked screen.")
                              : _("Passwords that programs keep for them stay locked with the old one."));
  (old ? old : wanted)->take_focus();
  NewPassword out;
  if (!form.run(_("Change"), [&] {
        out = {.old = old ? old->value() : "", .wanted = wanted->value()};
        const std::string wrong = wrong_with_password(out.wanted, again->value());
        form.hint(wrong);
        return wrong.empty();
      }))
    return std::nullopt;
  return out;
}

std::optional<std::string> ask_shown_name(const std::string &now) {
  N_Group::current(nullptr);
  nde::Form form(_("Change the name"), kProgram);
  auto *name = form.add<N_Input>(_("Name"));
  name->value(now.c_str());
  form.add_hint(_("What others see. The name to log in with stays."));
  name->take_focus();
  std::string out;
  if (!form.run(_("Change"), [&] {
        out = name->value();
        const std::string wrong = out.empty() ? _("The name is missing.") : wrong_with_shown(out);
        form.hint(wrong);
        return wrong.empty();
      }))
    return std::nullopt;
  return out;
}

}  // namespace nexo
