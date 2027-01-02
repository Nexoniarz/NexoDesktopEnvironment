// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "colours.hpp"

#include <algorithm>
#include <cmath>

namespace nde {

namespace {

struct Hsv {
  double hue = 0, saturation = 0, value = 0;  // the hue in degrees
};

Hsv hsv(int r, int g, int b) {
  const int most = std::max({r, g, b}), least = std::min({r, g, b}), range = most - least;
  if (range == 0) return {0, 0, most / 255.0};
  double hue = 0;
  if (most == r) hue = static_cast<double>(g - b) / range;
  else if (most == g) hue = static_cast<double>(b - r) / range + 2;
  else hue = static_cast<double>(r - g) / range + 4;
  return {hue < 0 ? hue * 60 + 360 : hue * 60, static_cast<double>(range) / most, most / 255.0};
}

}  // namespace

std::optional<Hue> hue_by_name(std::string_view name) {
  const auto it = std::ranges::find(kHues, name, &HueInfo::name);
  return it == kHues.end() ? std::nullopt : std::optional(it->hue);
}

Hue main_hue(std::span<const unsigned char> pixels, std::size_t channels) {
  constexpr double kGrey = 0.3, kDark = 0.25;   // below these nobody sees a colour
  constexpr double kEnough = 0.04;              // of all the pixels
  std::array<double, kHues.size()> angles{}, votes{};
  for (std::size_t i = 1; i < kHues.size(); ++i) {
    const auto rgb = static_cast<int>(kHues[i].rgb);
    angles[i] = hsv(rgb >> 16, rgb >> 8 & 255, rgb & 255).hue;
  }
  // The accent is a bluish green, but what looks green begins near yellow.
  constexpr double kMiddleOfGreen = 135;
  angles[static_cast<std::size_t>(Hue::Green)] = kMiddleOfGreen;
  if (channels < 3) return Hue::Plain;
  for (std::size_t at = 0; at + channels <= pixels.size(); at += channels) {
    if (channels > 3 && pixels[at + 3] < 128) continue;
    const Hsv pixel = hsv(pixels[at], pixels[at + 1], pixels[at + 2]);
    if (pixel.saturation < kGrey || pixel.value < kDark) continue;
    const auto distance = [&](std::size_t i) {
      const double d = std::abs(pixel.hue - angles[i]);
      return std::min(d, 360 - d);
    };
    std::size_t nearest = 1;
    for (std::size_t i = 2; i < kHues.size(); ++i)
      if (distance(i) < distance(nearest)) nearest = i;
    votes[nearest] += pixel.saturation * pixel.value;
  }
  const auto winner = std::ranges::max_element(votes);
  if (*winner < kEnough * static_cast<double>(pixels.size() / channels)) return Hue::Plain;
  return kHues[static_cast<std::size_t>(winner - votes.begin())].hue;
}

Hue hue_for_name(std::string_view name) {
  std::uint32_t hash = 2166136261U;  // FNV-1a
  for (const char ch : name) hash = (hash ^ static_cast<unsigned char>(ch)) * 16777619U;
  return kHues[1 + hash % (kHues.size() - 1)].hue;
}

std::optional<Pattern> pattern_by_name(std::string_view name) {
  for (const auto &[pattern, its_name] : kPatterns)
    if (its_name == name) return pattern;
  return std::nullopt;
}

}  // namespace nde
