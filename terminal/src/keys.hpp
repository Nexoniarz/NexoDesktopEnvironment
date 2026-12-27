// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What the keys and the mouse say to a program. Without the toolkit; the
// numbers of the keys are those of X, which NTK uses too.
#pragma once

#include <string>
#include <string_view>

#include "vt/terminal.hpp"

namespace nexo {

struct Held {
  bool shift = false, alt = false, control = false;
};

// Nothing for keys that say nothing (Shift alone, for example).
std::string key_bytes(int key, std::string_view text, Held held, const vt::Terminal &terminal);

enum class MouseEvent { Press, Release, Move };
constexpr int kWheelUp = 64, kWheelDown = 65, kNoButton = 3;

// `button`: 0 left, 1 middle, 2 right, or one of those above. Places from 0.
std::string mouse_bytes(MouseEvent event, int button, int column, int row, Held held,
                        const vt::Terminal &terminal);

// Pasted text, without anything that could end the paste or act as a key.
std::string paste_bytes(std::string_view text, bool bracketed);

}  // namespace nexo
