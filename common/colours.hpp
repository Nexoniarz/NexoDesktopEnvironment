// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The colours of tiles and backgrounds.
#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace nde {

enum class Hue : std::uint8_t { Plain, Blue, Green, Amber, Orange, Red, Rose, Violet };

struct HueInfo {
  Hue hue;
  std::string_view name;  // in the configuration
  std::uint32_t rgb;
  bool dark_text;         // what can be read on it
};

// ReliefUI's accents, and its colours for warnings and danger.
constexpr std::array<HueInfo, 8> kHues{{{Hue::Plain, "none", 0x000000, false},
                                        {Hue::Blue, "blue", 0x1d8cf0, false},
                                        {Hue::Green, "green", 0x00b07a, true},
                                        {Hue::Amber, "amber", 0xffad1f, true},
                                        {Hue::Orange, "orange", 0xff5a1f, false},
                                        {Hue::Red, "red", 0xf4212e, false},
                                        {Hue::Rose, "rose", 0xee2b7f, false},
                                        {Hue::Violet, "violet", 0x8b5cf6, false}}};

constexpr const HueInfo &info(Hue hue) { return kHues[static_cast<std::size_t>(hue)]; }
std::optional<Hue> hue_by_name(std::string_view name);

// A colour of the user's own, "#1d8cf0": 0xRRGGBB.
constexpr std::optional<std::uint32_t> read_rgb(std::string_view text) {
  constexpr std::size_t kLength = 7;
  if (text.size() != kLength || text[0] != '#') return std::nullopt;
  std::uint32_t rgb = 0;
  for (const char c : text.substr(1)) {
    std::uint32_t digit = 0;
    if (c >= '0' && c <= '9') digit = static_cast<std::uint32_t>(c - '0');
    else if (c >= 'a' && c <= 'f') digit = static_cast<std::uint32_t>(c - 'a') + 10;
    else return std::nullopt;  // capitals too: one colour has one text
    rgb = rgb << 4 | digit;
  }
  return rgb;
}

// The hue most of a picture has; Plain if it is grey. Pixels are RGB, or RGBA
// when `channels` is 4.
Hue main_hue(std::span<const unsigned char> pixels, std::size_t channels);

// Always the same one for a name, never Plain.
Hue hue_for_name(std::string_view name);

enum class Pattern : std::uint8_t { Plain, Waves, Ribbons, Rings, Triangles, Hexagons, Flowers, Confetti };
constexpr std::array<std::pair<Pattern, std::string_view>, 8> kPatterns{
    {{Pattern::Plain, "plain"}, {Pattern::Waves, "waves"}, {Pattern::Ribbons, "ribbons"},
     {Pattern::Rings, "rings"}, {Pattern::Triangles, "triangles"}, {Pattern::Hexagons, "hexagons"},
     {Pattern::Flowers, "flowers"}, {Pattern::Confetti, "confetti"}}};

std::optional<Pattern> pattern_by_name(std::string_view name);
constexpr std::string_view name_of(Pattern pattern) {
  return kPatterns[static_cast<std::size_t>(pattern)].second;
}

// As WCAG has it: how light a colour is, from 0 to 1.
inline double luminance(std::uint32_t rgb) {
  const auto part = [rgb](int shift) {
    const double value = (rgb >> shift & 0xFFU) / 255.0;
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * part(16) + 0.7152 * part(8) + 0.0722 * part(0);
}

// How well one colour can be told from the other, from 1 to 21.
inline double contrast(std::uint32_t a, std::uint32_t b) {
  const double one = luminance(a), two = luminance(b);
  return (std::max(one, two) + 0.05) / (std::min(one, two) + 0.05);
}

}  // namespace nde
