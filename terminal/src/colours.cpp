// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "colours.hpp"

#include <algorithm>

#include "i18n.hpp"

// Marks a text for the translators where it can't be translated yet.
#define N_(text) text

namespace nexo {

namespace {

struct Colours {
  const char *name;
  std::uint32_t ground, text, cursor;
  std::array<std::uint32_t, 16> basic;
};

constexpr const char *kOwn = "own";

constexpr Colours kSets[] = {
    {"dark", 0x101114, 0xe6e6e8, 0x5aa2ff,
     {0x2a2c31, 0xff6b6b, 0x5fd38a, 0xf2c14e, 0x5aa2ff, 0xc792ea, 0x4fd0d6, 0xc9cbd1,
      0x6b6f78, 0xff8f8f, 0x86e6a8, 0xffd97a, 0x8abfff, 0xdcb2f5, 0x7fe5ea, 0xffffff}},
    {"light", 0xffffff, 0x1d1f23, 0x1f6feb,
     {0x1d1f23, 0xc62f36, 0x1f7a3d, 0x8f6400, 0x1f5fd0, 0x8a3fc0, 0x0f7580, 0x8b9099,
      0x5d626b, 0xd8434a, 0x2a8f4b, 0xa57400, 0x3376e6, 0x9d55d2, 0x178a96, 0xd5d8dd}},
    {"black", 0x000000, 0xf0f0f0, 0xffffff,
     {0x1c1c1c, 0xff5c57, 0x5af78e, 0xf3f99d, 0x57c7ff, 0xff6ac1, 0x9aedfe, 0xd0d0d0,
      0x686868, 0xff8782, 0x86ffae, 0xfaffbe, 0x8ad8ff, 0xff96d3, 0xc0f5ff, 0xffffff}},
    {"night", 0x141a2e, 0xd3dcf5, 0xffb454,
     {0x25304f, 0xff7a93, 0x9ece6a, 0xe0af68, 0x7aa2f7, 0xbb9af7, 0x7dcfff, 0xa9b1d6,
      0x5a668f, 0xff9fb1, 0xb9e08c, 0xf0c98d, 0xa0bdff, 0xd0b8ff, 0xa5defF, 0xffffff}},
    {"paper", 0xf7efdc, 0x4a3f35, 0xb5532a,
     {0x4a3f35, 0xb03a2e, 0x5a7a1f, 0x9a6700, 0x2f6690, 0x8b4a86, 0x2a7a72, 0x9c8f7c,
      0x7a6d5d, 0xc64b3e, 0x6b8f2a, 0xb07a10, 0x3f7dab, 0xa05d9b, 0x358f86, 0xe0d4ba}},
};

}  // namespace

const std::vector<ColourSet> &colour_sets() {
  static const std::vector<ColourSet> sets{{"auto", N_("Like the desktop")}, {"dark", N_("Dark")},
                                           {"light", N_("Light")},           {"black", N_("Black")},
                                           {"night", N_("Night blue")},      {"paper", N_("Paper")},
                                           {"own", N_("My own")}};
  return sets;
}

void make_own(Options &options, bool dark_desktop) {
  if (options.colours == kOwn) return;
  const vt::Palette now = palette_of(options, dark_desktop);
  options.text = now.text;
  options.own_ground = now.ground;
  options.cursor_colour = now.cursor;
  std::copy_n(now.colours.begin(), options.palette.size(), options.palette.begin());
  options.colours = kOwn;
}

vt::Palette palette_of(const Options &options, bool dark_desktop) {
  const std::string &name = options.colours;
  const std::string wanted = name == "auto" || name.empty() ? (dark_desktop ? "dark" : "light") : name;
  const auto *found = std::ranges::find_if(kSets, [&](const Colours &set) { return wanted == set.name; });
  const Colours &set = found == std::end(kSets) ? kSets[dark_desktop ? 0 : 1] : *found;
  vt::Palette out;
  out.ground = set.ground;
  out.text = set.text;
  out.cursor = set.cursor;
  std::ranges::copy(set.basic, out.colours.begin());
  if (name == kOwn) {
    out.ground = options.own_ground;
    out.text = options.text;
    out.cursor = options.cursor_colour;
    std::ranges::copy(options.palette, out.colours.begin());
  }
  // The rest is the same everywhere: a cube of 6 by 6 by 6, and 24 greys.
  const auto level = [](std::uint32_t i) { return i ? 55 + 40 * i : 0U; };
  for (std::uint32_t i = 0; i < 216; ++i)
    out.colours[16 + i] = level(i / 36) << 16 | level(i / 6 % 6) << 8 | level(i % 6);
  for (std::uint32_t i = 0; i < 24; ++i) out.colours[232 + i] = (8 + 10 * i) * 0x010101U;
  return out;
}

}  // namespace nexo
