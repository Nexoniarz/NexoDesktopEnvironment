// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The windows that ask for names and passwords of accounts.
#pragma once

#include <optional>
#include <string>

namespace nexo {

struct NewAccount {
  std::string name, shown, password;
  bool administrator = false;
};
std::optional<NewAccount> ask_new_account();

struct NewPassword {
  std::string old, wanted;
};
// For somebody else (`whose`), or with "" for the user's own, which needs the old one too.
std::optional<NewPassword> ask_new_password(const std::string &whose);

std::optional<std::string> ask_shown_name(const std::string &now);

}  // namespace nexo
