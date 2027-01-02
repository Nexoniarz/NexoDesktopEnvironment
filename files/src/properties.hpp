// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What there is to know about files, in a window of its own.
#pragma once

#include <vector>

#include "listing.hpp"

namespace nexo {

class Shared;

// The window deletes itself when it is closed.
void show_properties(const std::vector<Item> &items, Shared &shared);  // which stays

}  // namespace nexo
