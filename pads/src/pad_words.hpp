// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What another program of the desktop tells nexo-pads: a word in a message to
// whoever owns the selection _NEXO_PADS.
#pragma once

#include <array>
#include <string_view>

namespace nde {

enum class PadWord : long { Keyboard = 1, Mouse = 2, Overlay = 3, Reload = 4 };
constexpr std::array<std::pair<std::string_view, PadWord>, 4> kPadWords{
    {{"--keyboard", PadWord::Keyboard}, {"--mouse", PadWord::Mouse}, {"--overlay", PadWord::Overlay}, {"--reload", PadWord::Reload}}};

bool tell_pads(PadWord word);  // false if it doesn't run

}  // namespace nde
