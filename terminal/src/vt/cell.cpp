// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "cell.hpp"

#include <algorithm>
#include <iterator>
#include <span>
#include <string_view>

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

bool is_ambiguous(char32_t c) { return c >= 0xa1 && contains(kAmbiguousRanges, c); }

bool may_be_emoji(char32_t c) {
  constexpr std::u32string_view kOthers = U"#*0123456789©®‼⁉™ℹⓂ⤴⤵〰〽㊗㊙";
  return c >= 0x1f000 ? c < 0x20000
         : c >= 0x2600 && c < 0x27c0 ? true
         : (c >= 0x2194 && c <= 0x21aa) || (c >= 0x231a && c <= 0x23ff) || (c >= 0x25aa && c <= 0x25fe) ||
               (c >= 0x2b05 && c <= 0x2b55) || kOthers.find(c) != std::u32string_view::npos;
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

std::u32string characters_of(std::string_view utf8) {
  std::u32string out;
  for (std::size_t i = 0; i < utf8.size();) {
    const auto first = static_cast<unsigned char>(utf8[i++]);
    const int more = first < 0x80 ? 0 : first >= 0xc2 && first < 0xe0 ? 1 : first >= 0xe0 && first < 0xf0 ? 2
                     : first >= 0xf0 && first < 0xf5 ? 3 : -1;
    if (more < 0) continue;
    char32_t c = more == 0 ? first : first & (0x3fU >> more);
    int read = 0;
    for (; read < more && i < utf8.size() && (static_cast<unsigned char>(utf8[i]) & 0xc0) == 0x80; ++read)
      c = c << 6 | (static_cast<unsigned char>(utf8[i++]) & 0x3fU);
    const bool too_long = (more == 2 && c < 0x800) || (more == 3 && c < 0x10000);
    if (read == more && !too_long && c <= 0x10ffff && (c < 0xd800 || c > 0xdfff)) out += c;
  }
  return out;
}

}  // namespace nexo::vt
