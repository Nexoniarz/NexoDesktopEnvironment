// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A card with facts: the names on the left, what they are on the right.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace nde {

// Names and what they are, such as "Memory" and "16 GiB".
using Facts = std::vector<std::pair<std::string, std::string>>;

// In the current group, without the empty ones. Returns its height; 0 if there are none.
int add_facts(int x, int y, int w, const Facts &facts);

}  // namespace nde
