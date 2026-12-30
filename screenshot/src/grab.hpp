// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What is on the screen now, in pixels.
#pragma once

#include <optional>

#include "shot.hpp"

namespace nde {

std::optional<Shot> grab_screen();
// The active window with its frame; nullopt if there is none.
std::optional<Area> active_window();

}  // namespace nde
