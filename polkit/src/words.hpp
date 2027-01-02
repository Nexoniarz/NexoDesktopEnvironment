// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What polkit's helper says, line by line.
#pragma once

#include <string>
#include <string_view>

namespace nde {

struct Word {
  enum class Kind { AskSecret, Ask, Info, Error, Success, Failure };
  Kind kind = Kind::Failure;
  std::string text;
};

// One line without its end. What it doesn't know is a failure.
Word read_word(std::string_view line);

// Undoes GLib's g_strescape(): \n, \", \303 and so on.
std::string unescape(std::string_view text);

}  // namespace nde
