// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The keyboard layouts that the X server knows (xkeyboard-config).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct KeyboardLayout {
  std::string id;    // "pl"
  std::string name;  // "Polish", or in the user's language
};

std::vector<KeyboardLayout> parse_layouts(std::string_view rules);  // the text of evdev.lst
std::vector<KeyboardLayout> keyboard_layouts();  // by name; empty if the files aren't found

}  // namespace nde
