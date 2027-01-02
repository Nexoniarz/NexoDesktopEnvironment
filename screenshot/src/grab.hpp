// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What is on the screen now, in pixels.
#pragma once

#include <optional>

#include "shot.hpp"

namespace nde {

std::optional<Shot> grab_screen();
// Menus of programs keep the pointer and the keyboard for themselves. After this they are free,
// unless a program doesn't give them up.
void close_menus();
// The active window with its frame; nullopt if there is none.
std::optional<Area> active_window();

}  // namespace nde
