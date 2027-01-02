// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "key_codes.hpp"

#include <NTK/platform.H>
#include <X11/keysym.h>

#include <algorithm>
#include <map>

namespace nde {

std::vector<std::uint8_t> codes_of(const std::string &combination) {
  static const std::map<std::string, KeySym> kHeld{
      {"Ctrl", XK_Control_L}, {"Alt", XK_Alt_L}, {"Shift", XK_Shift_L}, {"Super", XK_Super_L}, {"AltGr", XK_ISO_Level3_Shift}};
  std::vector<std::uint8_t> out;
  for (std::size_t from = 0; from <= combination.size();) {
    // "+" itself can be the last key.
    const std::size_t plus = combination.find('+', from + 1), end = std::min(plus, combination.size());
    const std::string word = combination.substr(from, end - from);
    from = end + 1;
    const auto held = kHeld.find(word);
    const KeySym symbol = held != kHeld.end() ? held->second : XStringToKeysym(word.c_str());
    const KeyCode code = symbol == NoSymbol ? 0 : XKeysymToKeycode(n_display, symbol);
    if (code == 0) return {};
    out.push_back(code);
  }
  return out;
}

}  // namespace nde
