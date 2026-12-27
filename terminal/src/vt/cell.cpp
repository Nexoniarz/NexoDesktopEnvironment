// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "cell.hpp"

#include <algorithm>
#include <iterator>
#include <span>

namespace nexo::vt {

namespace {

struct Range {
  char32_t first, last;
};

#include "tables.inc"

bool contains(std::span<const Range> ranges, char32_t c) {
  const auto it = std::ranges::lower_bound(ranges, c, {}, &Range::last);
  return it != ranges.end() && it->first <= c;
}

}  // namespace

int width_of(char32_t c) {
  constexpr char32_t kFirstMark = 0x300;  // everything before it is one place wide
  if (c < 0x20 || (c >= 0x7f && c < 0xa0)) return -1;
  if (c < kFirstMark) return 1;
  if (contains(kZeroRanges, c)) return 0;
  return contains(kWideRanges, c) ? 2 : 1;
}

const unsigned char *box_lines(char32_t c) {
  constexpr char32_t kFirst = 0x2500;
  if (c < kFirst || c >= kFirst + std::size(kBox)) return nullptr;
  const unsigned char *lines = kBox[c - kFirst];
  return lines[0] || lines[1] || lines[2] || lines[3] ? lines : nullptr;
}

void append_utf8(std::string &to, char32_t c) {
  const auto put = [&to](char32_t byte) { to += static_cast<char>(static_cast<unsigned char>(byte)); };
  if (c < 0x80) {
    put(c);
  } else if (c < 0x800) {
    put(0xc0 | c >> 6);
    put(0x80 | (c & 0x3f));
  } else if (c < 0x10000) {
    put(0xe0 | c >> 12);
    put(0x80 | (c >> 6 & 0x3f));
    put(0x80 | (c & 0x3f));
  } else {
    put(0xf0 | (c >> 18 & 7));
    put(0x80 | (c >> 12 & 0x3f));
    put(0x80 | (c >> 6 & 0x3f));
    put(0x80 | (c & 0x3f));
  }
}

}  // namespace nexo::vt
