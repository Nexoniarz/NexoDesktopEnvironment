// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The arithmetic of night light.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace nde {

// How much of each colour is left in light of this temperature, from 0 to 1.
struct Warmth {
  double red = 1, green = 1, blue = 1;
};
Warmth warmth(std::uint32_t kelvin);

std::vector<std::uint16_t> scaled(const std::vector<std::uint16_t> &ramp, double by);
// The same but for rounding: hardware often keeps 8 or 10 bits.
bool close_to(const std::vector<std::uint16_t> &a, const std::vector<std::uint16_t> &b);
std::vector<std::uint16_t> straight_ramp(std::size_t size);  // one that changes nothing

}  // namespace nde
