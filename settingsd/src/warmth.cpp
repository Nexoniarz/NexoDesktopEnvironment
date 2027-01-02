// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "warmth.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace nde {

Warmth warmth(std::uint32_t kelvin) {
  constexpr std::uint32_t kNeutral = 6500;
  if (kelvin >= kNeutral) return {1, 1, 1};
  // Tanner Helland's approximation of a black body's colour, below 6600 K.
  const double t = kelvin / 100.0;
  const auto part = [](double v) { return std::clamp(v / 255, 0.0, 1.0); };
  return {1, part(99.4708025861 * std::log(std::max(t, 1.0)) - 161.1195681661),
          t <= 19 ? 0 : part(138.5177312231 * std::log(t - 10) - 305.0447927307)};
}

std::vector<std::uint16_t> scaled(const std::vector<std::uint16_t> &ramp, double by) {
  std::vector<std::uint16_t> out(ramp.size());
  std::ranges::transform(ramp, out.begin(), [by](std::uint16_t v) {
    return static_cast<std::uint16_t>(std::lround(v * std::clamp(by, 0.0, 1.0)));
  });
  return out;
}

bool close_to(const std::vector<std::uint16_t> &a, const std::vector<std::uint16_t> &b) {
  constexpr int kStep = 65535 / 255 + 1;  // of 8 bits
  return std::ranges::equal(a, b, [](int x, int y) { return std::abs(x - y) <= kStep; });
}

std::vector<std::uint16_t> straight_ramp(std::size_t size) {
  constexpr std::size_t kFull = 65535;
  std::vector<std::uint16_t> out(size);
  for (std::size_t i = 0; i < size; ++i)
    out[i] = static_cast<std::uint16_t>(size > 1 ? i * kFull / (size - 1) : kFull);
  return out;
}

}  // namespace nde
