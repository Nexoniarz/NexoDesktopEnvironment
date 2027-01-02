// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "soft.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace nexowm {

namespace {

// How much of a pixel at this distance is inside the circle.
double inside(double radius, double distance) { return std::clamp(radius - distance + 0.5, 0.0, 1.0); }

}  // namespace

std::vector<std::uint8_t> corner_line(int radius, int width) {
  std::vector<std::uint8_t> out;
  for (int y = 0; y < radius; ++y)
    for (int x = 0; x < radius; ++x) {
      const double distance = std::hypot(radius - x - 0.5, radius - y - 0.5);
      out.push_back(static_cast<std::uint8_t>(std::lround(255 * (inside(radius, distance) - inside(radius - width, distance)))));
    }
  return out;
}

std::vector<std::uint8_t> corner_coverage(int radius) {
  std::vector<std::uint8_t> out;
  for (int y = 0; y < radius; ++y)
    for (int x = 0; x < radius; ++x) {
      const double distance = std::hypot(radius - x - 0.5, radius - y - 0.5);
      out.push_back(static_cast<std::uint8_t>(std::lround(255 * inside(radius, distance))));
    }
  return out;
}

const ShadowKind &shadow_kind(int level) {
  static constexpr std::array<ShadowKind, kShadowKinds> kKinds{{{8, 0.22, 3}, {10, 0.26, 4}, {16, 0.40, 8}}};
  return kKinds[static_cast<std::size_t>(std::clamp(level, 1, kShadowKinds) - 1)];
}

int shadow_reach(const ShadowKind &kind) {
  constexpr double kSigmas = 2.6;  // beyond, less than a step of a colour is left
  return static_cast<int>(std::ceil(kind.softness * kSigmas));
}

std::vector<double> shadow_profile(const ShadowKind &kind) {
  const int reach = shadow_reach(kind);
  std::vector<double> out;
  for (int i = 0; i < 2 * reach; ++i)
    out.push_back(0.5 * (1 + std::erf((i + 0.5 - reach) / (kind.softness * std::numbers::sqrt2))));
  // Down to nothing at the end, or it would have an edge of its own.
  const double least = out.front();
  for (double &value : out) value = std::clamp((value - least) / (1 - 2 * least), 0.0, 1.0);
  return out;
}

}  // namespace nexowm
