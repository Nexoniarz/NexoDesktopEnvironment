// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <string>
#include <vector>

namespace nexo {

// The families of fonts of this computer, by name; `fixed`: only those whose letters are all
// equally wide.
std::vector<std::string> font_families(bool fixed);

}  // namespace nexo
