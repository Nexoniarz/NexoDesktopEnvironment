// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Asks for a sound of the desktop. The taskbar plays them: it has a connection
// to the sound server anyway, and one place decides whether sounds are wanted.
#pragma once

#include "cues.hpp"

namespace nde {

// The selection whose owner gets the message of the same name, with the number of the cue.
constexpr const char *kCueSelection = "_NEXO_SOUND";

void send_cue(Cue cue);  // without a taskbar nothing happens

// From now on, pressing a button or a menu in this program makes a click.
void click_on_presses();

}  // namespace nde
