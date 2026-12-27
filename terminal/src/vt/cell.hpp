// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What one place of the terminal shows.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nexo::vt {

// A colour: the terminal's own, one of the 256, or any.
using Colour = std::uint32_t;
constexpr Colour kDefaultColour = 0;
constexpr Colour kIndexed = 1U << 24, kDirect = 2U << 24, kColourKind = 3U << 24;
constexpr Colour indexed(std::uint32_t i) { return kIndexed | (i & 0xffU); }
constexpr Colour direct(std::uint32_t rgb) { return kDirect | (rgb & 0xffffffU); }

enum Attribute : std::uint16_t {
  kBold = 1U << 0,
  kDim = 1U << 1,
  kItalic = 1U << 2,
  kBlink = 1U << 3,
  kInverse = 1U << 4,
  kInvisible = 1U << 5,
  kStrike = 1U << 6,
  kOverline = 1U << 7,
  kWide = 1U << 8,       // it covers the next place too
  kWideRest = 1U << 9,   // which is this one
  kUnderlineShift = 10,  // three bits: see Underline
  kProtected = 1U << 13,  // programs may ask for this to be left when the screen is erased
};
enum class Underline : std::uint16_t { Off, Single, Double, Curly, Dotted, Dashed };
constexpr std::uint16_t kUnderlineBits = 7U << kUnderlineShift;

struct Cell {
  char32_t ch = 0;  // 0: nothing; from kClusters on: one of the terminal's clusters
  Colour fg = kDefaultColour, bg = kDefaultColour;
  std::uint16_t attributes = 0;
  std::uint16_t spare = 0;  // no gap, so a cell is copied and compared as a whole

  Underline underline() const { return static_cast<Underline>((attributes & kUnderlineBits) >> kUnderlineShift); }
  bool operator==(const Cell &) const = default;
};

// Characters with marks on them are kept beside the cells, and found by number.
constexpr char32_t kClusters = 0x200000;

struct Line {
  std::vector<Cell> cells;
  int used = 0;          // from here on they are all empty: short lines are cleared faster
  bool wrapped = false;  // the text goes on in the next line
};

// 0, 1 or 2 places; -1 for control characters.
int width_of(char32_t c);

// The lines of a box drawing (U+2500 to U+257F) up, right, down and left:
// 0 none, 1 light, 2 heavy, 3 double. nullptr if it isn't made of these.
const unsigned char *box_lines(char32_t c);

void append_utf8(std::string &to, char32_t c);

}  // namespace nexo::vt
