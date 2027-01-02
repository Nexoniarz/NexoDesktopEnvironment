// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The numbers behind soft edges: how much of a pixel a round corner covers,
// and how dark a shadow is. No X11 in here.
#pragma once

#include <cstdint>
#include <vector>

namespace nexowm {

// The top left corner, radius * radius bytes: 0 outside, 255 inside.
std::vector<std::uint8_t> corner_coverage(int radius);

// Likewise of a line this wide along the edge.
std::vector<std::uint8_t> corner_line(int radius, int width);

// How a window stands above what is behind it.
struct ShadowKind {
  double softness;  // the sigma of the blur, in pixels
  double darkness;  // 0 to 1
  int drop;         // how far it is moved down
};
constexpr int kShadowKinds = 3;  // 1: a panel or popup, 2: a window, 3: the one in use
const ShadowKind &shadow_kind(int level);

// Along a line across a straight edge: `reach` pixels outside of it, then as
// many inside, each 0 to 1. A corner is the product of two of them.
std::vector<double> shadow_profile(const ShadowKind &kind);
int shadow_reach(const ShadowKind &kind);

}  // namespace nexowm
