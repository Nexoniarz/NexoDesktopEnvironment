// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nde {

// The codes of keys such as "Ctrl+Shift+a" in the layout in use; empty if one isn't on the keyboard.
std::vector<std::uint8_t> codes_of(const std::string &combination);

}  // namespace nde
