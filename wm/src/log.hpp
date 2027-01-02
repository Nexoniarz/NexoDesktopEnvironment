// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <cstdio>
#include <string>

namespace nexowm {

// One line on standard error, which the session writes to its log. Control
// characters are replaced: some of the text comes from other programs.
inline void log_line(std::string message) {
  for (char &ch : message)
    if (static_cast<unsigned char>(ch) < 0x20) ch = '?';
  std::fprintf(stderr, "nexowm: %s\n", message.c_str());
}

}  // namespace nexowm
