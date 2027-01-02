// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The short sounds of the desktop. They are computed, so there are no files to
// install or to have a licence for.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace nde {

enum class Cue { Click, Notice, Connected, Disconnected, Level };
constexpr std::array<Cue, 5> kCues{Cue::Click, Cue::Notice, Cue::Connected, Cue::Disconnected, Cue::Level};

constexpr int kCueRate = 48000;  // samples a second, one channel

const char *cue_name(Cue cue);  // for the sound server
std::vector<std::int16_t> cue_samples(Cue cue);

}  // namespace nde
