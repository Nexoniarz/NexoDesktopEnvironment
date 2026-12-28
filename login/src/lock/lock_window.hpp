// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#pragma once

#include <string>

#include "channel.hpp"

namespace nexo {

constexpr int kUnlocked = 42;  // how the process ends when PAM has agreed, and in no other case

// Runs until PAM lets the user in. Writes a byte to `ready` when nothing but
// this gets the keyboard and the mouse any more.
int show_lock_window(Channel channel, const std::string &user, int ready);

}  // namespace nexo
