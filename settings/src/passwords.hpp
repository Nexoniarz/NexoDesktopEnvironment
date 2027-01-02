// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Names to log in with, and passwords. Without the toolkit.
#pragma once

#include <string>
#include <string_view>

namespace nexo {

// Whether every system takes it as the name of a user.
bool good_login_name(std::string_view name);

// "zofia" for "Zofia Nowak"; `plain` is the name without capitals and accents. "" if nothing is left.
std::string suggested_login_name(std::string_view plain);

// As /etc/shadow has it, with new salt. "" if the system can't.
std::string hash_of(const std::string &password);

// What passwd has said besides its questions, which are on the same lines.
std::string complaint_of(const std::string &output);

}  // namespace nexo
